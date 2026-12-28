#include "ManagedStorage.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
void fail(QString* error, const QString& text) { if (error) *error = text; }
QString category(ContentKind kind) { return kind == ContentKind::Websites ? "websites" : "documents"; }
QString normalized(const QString& path)
{
    const QFileInfo info(path);
    const auto canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(QDir::fromNativeSeparators(info.absoluteFilePath())) : canonical;
}
bool within(const QString& path, const QString& root)
{
    return path.compare(root, Qt::CaseInsensitive) == 0
        || path.startsWith(root + '/', Qt::CaseInsensitive);
}
bool regularPath(const QString& path)
{
    for (QFileInfo info(path); !info.isRoot(); info.setFile(info.absolutePath()))
        if (info.isSymLink() || info.isJunction()) return false;
    return true;
}
StoredContent record(const QSqlQuery& query, const QString& data)
{
    return {query.value(0).toString(), query.value(1).toString(),
        QDir(data).filePath(query.value(2).toString()),
        query.value(3).toString() == "websites" ? ContentKind::Websites : ContentKind::Documents};
}
bool copyFile(const QFileInfo& info, const QString& target, const ContentCopyOptions& options,
    int* files, qint64* bytes, QString* error)
{
    if (!info.isFile() || !regularPath(info.absoluteFilePath())) {
        fail(error, QStringLiteral("不保存链接、联接点或特殊文件：%1").arg(info.fileName())); return false;
    }
    if (++*files > options.maxFiles || (*bytes += info.size()) > options.maxBytes) {
        fail(error, QStringLiteral("保存内容超过上限（%1 个文件、%2 MiB）；请选择具体的网页产物或文档子目录。")
            .arg(options.maxFiles).arg(options.maxBytes / (1024 * 1024))); return false;
    }
    if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(info.absoluteFilePath(), target)) {
        fail(error, QStringLiteral("无法保存文件：%1").arg(info.fileName())); return false;
    }
    if (!QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner)) {
        fail(error, QStringLiteral("无法设置副本的写入权限：%1").arg(info.fileName())); return false;
    }
    const QFileInfo after(info.absoluteFilePath());
    if (after.size() != info.size() || after.lastModified() != info.lastModified()
        || QFileInfo(target).size() != info.size()) {
        fail(error, QStringLiteral("保存时源文件发生变化，请稍后重试：%1").arg(info.fileName())); return false;
    }
    return true;
}
}

QSqlDatabase ManagedStorage::connection() const
{
    return QSqlDatabase::database(m_database.connectionName_, false);
}
bool ManagedStorage::initialize(QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (query.exec("CREATE TABLE IF NOT EXISTS managed_contents("
                   "id TEXT PRIMARY KEY,source_path TEXT NOT NULL COLLATE NOCASE,"
                   "relative_path TEXT NOT NULL UNIQUE,category TEXT NOT NULL "
                   "CHECK(category IN('websites','documents')),created_at TEXT NOT NULL,"
                   "UNIQUE(category,source_path))")) return true;
    fail(error, query.lastError().text()); return false;
}
QString ManagedStorage::rootDirectory() const { return QDir(m_database.dataDirectory()).filePath("library"); }
bool ManagedStorage::ensureDirectories(QString* error) const
{
    for (const auto& name : {QString("websites"), QString("documents")}) {
        const auto path = QDir(rootDirectory()).filePath(name);
        if (!regularPath(path) || !QDir().mkpath(path)) {
            fail(error, QStringLiteral("无法创建夜航资料目录：%1").arg(path)); return false;
        }
    }
    return true;
}
std::optional<StoredContent> ManagedStorage::fromSource(const QString& source, ContentKind kind) const
{
    QSqlQuery query(connection());
    query.prepare("SELECT id,source_path,relative_path,category FROM managed_contents WHERE source_path=? AND category=?");
    query.addBindValue(normalized(source)); query.addBindValue(category(kind));
    return query.exec() && query.next() ? std::optional<StoredContent>(record(query, m_database.dataDirectory())) : std::nullopt;
}
std::optional<StoredContent> ManagedStorage::containing(const QString& path) const
{
    if (!regularPath(path)) return std::nullopt;
    const auto target = normalized(path);
    QSqlQuery query(connection());
    if (!query.exec("SELECT id,source_path,relative_path,category FROM managed_contents ORDER BY length(relative_path) DESC"))
        return std::nullopt;
    while (query.next()) {
        const auto value = record(query, m_database.dataDirectory());
        const auto base = QDir(rootDirectory()).filePath(category(value.kind) + '/' + value.id);
        if (within(target, value.path) && within(value.path, base) && regularPath(target)
            && within(normalized(value.path), normalized(base))) return value;
    }
    return std::nullopt;
}
bool ManagedStorage::copyTree(const QString& source, const QString& destination,
    const ContentCopyOptions& options, int* files, qint64* bytes, QString* error)
{
    if (!regularPath(source) || !regularPath(destination) || !QFileInfo(source).isDir()
        || !QDir(source).isReadable() || QFileInfo::exists(destination)) {
        fail(error, QStringLiteral("保存目录无效、包含链接或目标已存在。")); return false;
    }
    if (within(normalized(destination), normalized(source))) {
        fail(error, QStringLiteral("不能将目录复制到其内部。")); return false;
    }
    QStringList pending{source};
    int directories = 0;
    while (!pending.isEmpty()) {
        if (++directories > options.maxFiles) { fail(error, QStringLiteral("目录数量超过保存上限。")); return false; }
        const auto current = pending.takeLast();
        const auto relative = QDir(source).relativeFilePath(current);
        const auto target = QDir(destination).filePath(relative);
        if (!regularPath(current) || !QDir(current).isReadable() || !QDir().mkpath(target)) {
            fail(error, QStringLiteral("无法保存目录或遇到链接：%1").arg(relative)); return false;
        }
        for (const auto& info : QDir(current).entryInfoList(
                 QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
            if (options.skipGenerated && info.isDir() && isGeneratedDirectory(info.fileName())) continue;
            if (info.isSymLink() || info.isJunction()) {
                fail(error, QStringLiteral("目录包含链接，请移除链接或选择实际内容目录：%1").arg(info.fileName())); return false;
            }
            if (info.isDir()) pending.append(info.absoluteFilePath());
            else if (!copyFile(info, QDir(target).filePath(info.fileName()), options, files, bytes, error)) return false;
        }
    }
    return true;
}
bool ManagedStorage::isGeneratedDirectory(const QString& name)
{
    static const QSet<QString> excluded{".git", ".svn", "node_modules", ".cache", ".venv", "__pycache__", ".vs", ".idea"};
    return excluded.contains(name);
}
bool ManagedStorage::hasPathLink(const QString& path) { return !regularPath(path); }
std::optional<StoredContent> ManagedStorage::preserve(const QString& source, ContentKind kind,
    const QStringList& resources, QString* error)
{
    if (error) error->clear();
    if (!QDir::isAbsolutePath(source) || !regularPath(source)) {
        fail(error, QStringLiteral("请选择不含链接的绝对文件或目录路径。")); return std::nullopt;
    }
    if (const auto existing = containing(source)) {
        if (existing->kind == kind) {
            auto value = *existing;
            value.path = normalized(source);
            return value;
        }
        fail(error, QStringLiteral("此内容已由夜航保存，请在原分类中使用。")); return std::nullopt;
    }
    if (const auto existing = fromSource(source, kind)) {
        if (QFileInfo::exists(existing->path) && containing(existing->path)) return existing;
        fail(error, QStringLiteral("之前保存的副本已缺失；请先恢复资料目录，不能覆盖已有登记。")); return std::nullopt;
    }
    const auto original = normalized(source);
    const QFileInfo info(original);
    const auto data = normalized(m_database.dataDirectory());
    if (!QDir::isAbsolutePath(source) || !info.exists() || info.isRoot() || !regularPath(source)
        || within(original, data) || within(data, original)) {
        fail(error, QStringLiteral("请选择存在的源文件或具体目录；不能保存夜航资料目录、其上级、内部文件或链接。")); return std::nullopt;
    }
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    const auto parent = QDir(rootDirectory()).filePath(category(kind));
    if (!regularPath(parent) || !QDir().mkpath(parent)) {
        fail(error, QStringLiteral("无法创建夜航资料子目录。")); return std::nullopt;
    }
    const auto final = QDir(parent).filePath(id);
    const auto staging = QDir(m_database.dataDirectory()).filePath(".managed-staging/" + id);
    if (!regularPath(QFileInfo(staging).absolutePath())) {
        fail(error, QStringLiteral("临时保存目录包含链接。")); return std::nullopt;
    }
    const auto target = QDir(staging).filePath(info.fileName());
    ContentCopyOptions options;
    if (kind == ContentKind::Websites) { options.maxFiles = 2048; options.maxBytes = 64 * 1024 * 1024; }
    int files = 0; qint64 bytes = 0;
    bool copied = info.isDir()
        ? copyTree(original, target, options, &files, &bytes, error)
        : copyFile(info, target, options, &files, &bytes, error);
    const QString sourceDirectory = info.absolutePath();
    QSet<QString> seen{original.toCaseFolded()};
    for (const auto& resource : resources) {
        if (!copied) break;
        const auto path = normalized(resource);
        if (seen.contains(path.toCaseFolded())) continue;
        seen.insert(path.toCaseFolded());
        const auto boundary = info.isDir() ? original : sourceDirectory;
        if (!within(path, boundary) || !regularPath(resource)) {
            fail(error, QStringLiteral("文档引用了所选目录之外的素材；请导入同时包含文档与素材的文件夹。")); copied = false; break;
        }
        if (info.isDir()) {
            if (!QFileInfo::exists(QDir(target).filePath(QDir(original).relativeFilePath(path)))) {
                fail(error, QStringLiteral("文档引用的素材未能保存：%1").arg(QFileInfo(path).fileName())); copied = false;
            }
            continue;
        }
        copied = copyFile(QFileInfo(path), QDir(staging).filePath(QDir(sourceDirectory).relativeFilePath(path)),
            options, &files, &bytes, error);
    }
    if (!copied || !QDir().rename(staging, final)) {
        QDir(staging).removeRecursively();
        if (copied) fail(error, QStringLiteral("无法完成资料目录切换。"));
        return std::nullopt;
    }
    const auto path = QDir(final).filePath(info.fileName());
    QSqlQuery query(connection());
    query.prepare("INSERT INTO managed_contents(id,source_path,relative_path,category,created_at) VALUES(?,?,?,?,?) "
                  "ON CONFLICT(category,source_path) DO NOTHING");
    query.addBindValue(id); query.addBindValue(original);
    query.addBindValue(QDir(m_database.dataDirectory()).relativeFilePath(path));
    query.addBindValue(category(kind)); query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!query.exec() || query.numRowsAffected() != 1) {
        QDir(final).removeRecursively();
        if (query.lastError().isValid()) { fail(error, query.lastError().text()); return std::nullopt; }
        const auto concurrent = fromSource(source, kind);
        if (concurrent && QFileInfo::exists(concurrent->path)) return concurrent;
        fail(error, QStringLiteral("保存记录发生变化，请重试。")); return std::nullopt;
    }
    return StoredContent{id, original, path, kind, true};
}

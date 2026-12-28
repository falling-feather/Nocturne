#include "DataLocation.h"
#include "ManagedStorage.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
void fail(QString* error, const QString& message) { if (error) *error = message; }
QString clean(const QString& path) { return QDir::cleanPath(QDir::fromNativeSeparators(path)); }
QString processIdentity(qint64 pid)
{
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!process) return {};
    FILETIME created{}, ended{}, kernel{}, user{};
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE
        && GetProcessTimes(process, &created, &ended, &kernel, &user);
    CloseHandle(process);
    return alive ? QString::number((quint64(created.dwHighDateTime) << 32) | created.dwLowDateTime) : QString();
#else
    return pid == QCoreApplication::applicationPid() ? QString::number(pid) : QString();
#endif
}
bool synced(QSettings& settings, QString* error)
{
    settings.sync();
    if (settings.status() == QSettings::NoError) return true;
    fail(error, QStringLiteral("无法保存资料目录配置。")); return false;
}
}

std::unique_ptr<QSettings> DataLocation::settings()
{
    const auto test = qApp ? qApp->property("nocturneLocationSettingsFile").toString() : QString();
    if (!test.isEmpty() && qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") == 1)
        return std::make_unique<QSettings>(test, QSettings::IniFormat);
    return std::make_unique<QSettings>(QSettings::NativeFormat, QSettings::UserScope,
        QStringLiteral("FeatherNote"), QStringLiteral("FeatherNote"));
}
QString DataLocation::legacy() { return QDir::home().filePath("NocturneData"); }
QString DataLocation::configured() {
    const auto value = settings()->value("storage/directory").toString();
    return value.isEmpty() ? QString() : clean(value);
}
QString DataLocation::current(QString* error)
{
    if (error) error->clear();
    const auto raw = settings()->value("storage/directory").toString();
    const auto directory = raw.isEmpty() ? legacy() : clean(raw);
    if (!QDir::isAbsolutePath(directory) || ManagedStorage::hasPathLink(directory)
        || ManagedStorage::hasPathLink(QDir(directory).filePath("notebook.sqlite3"))
        || !QFileInfo(QDir(directory).filePath("notebook.sqlite3")).isFile()) {
        fail(error, raw.isEmpty() ? QStringLiteral("尚未选择资料目录，请先启动夜航设置。")
            : QStringLiteral("配置的资料目录不可用，未创建空白资料库：%1\n请检查磁盘或恢复该目录。")
                .arg(QDir::toNativeSeparators(directory)));
        return {};
    }
    return QFileInfo(directory).canonicalFilePath();
}
QString DataLocation::suggested()
{
    const auto volume = QStorageInfo(QCoreApplication::applicationDirPath()).rootPath();
    return QDir(volume).filePath(QStringLiteral("夜航档案"));
}
bool DataLocation::configure(const QString& directory, QString* error, const QString& previous)
{
    if (error) error->clear();
    const auto path = QFileInfo(directory).canonicalFilePath();
    if (!QDir::isAbsolutePath(directory) || path.isEmpty() || QDir(path).isRoot()
        || ManagedStorage::hasPathLink(directory) || ManagedStorage::hasPathLink(QDir(path).filePath("notebook.sqlite3"))
        || !QFile::exists(QDir(path).filePath("notebook.sqlite3"))) {
        fail(error, QStringLiteral("请选择包含完整夜航资料的目录。")); return false;
    }
    auto config = settings();
    if (!previous.isEmpty() && clean(previous).compare(path, Qt::CaseInsensitive) != 0) {
        auto roots = config->value("storage/previousDirectories").toStringList();
        if (!roots.contains(previous, Qt::CaseInsensitive)) roots.append(previous);
        config->setValue("storage/previousDirectories", roots);
    }
    config->setValue("storage/directory", path);
    return synced(*config, error);
}
QString DataLocation::remapPath(const QString& path, const QString& from, const QString& to)
{
    if (path.isEmpty()) return path;
    const auto value = clean(path), old = clean(from);
    if (value.compare(old, Qt::CaseInsensitive) == 0) return clean(to);
    return value.startsWith(old + '/', Qt::CaseInsensitive) ? clean(to) + value.mid(old.size()) : path;
}
QString DataLocation::mapPath(const QString& path)
{
    if (path.isEmpty() || !QDir::isAbsolutePath(path)) return path;
    auto config = settings();
    const auto target = config->value("storage/directory").toString();
    if (target.isEmpty()) return path;
    for (const auto& previous : config->value("storage/previousDirectories").toStringList()) {
        const auto mapped = remapPath(path, previous, target);
        if (mapped != path) return mapped;
    }
    return path;
}
QUrl DataLocation::remapUrl(const QUrl& url, const QString& from, const QString& to)
{
    if (!url.isLocalFile()) return url;
    const auto path = remapPath(url.toLocalFile(), from, to);
    if (path == url.toLocalFile()) return url;
    auto result = QUrl::fromLocalFile(path);
    result.setQuery(url.query()); result.setFragment(url.fragment());
    return result;
}
QString DataLocation::rewriteHtml(const QString& html, const QString& from, const QString& to)
{
    QString result = html;
    // Only resource attributes change. Text, code, paragraph styles and captions stay intact.
    const QRegularExpression attributes(QStringLiteral(R"(((?:src|href)\s*=\s*)(["'])([^"']*)\2)"), QRegularExpression::CaseInsensitiveOption);
    auto matches = attributes.globalMatch(html);
    QList<QRegularExpressionMatch> found;
    while (matches.hasNext()) found.append(matches.next());
    for (auto it = found.crbegin(); it != found.crend(); ++it) {
        const QUrl url(it->captured(3).replace("&amp;", "&"));
        if (!url.isLocalFile()) continue;
        const auto mapped = remapUrl(url, from, to);
        if (mapped == url) continue;
        result.replace(it->capturedStart(3), it->capturedLength(3), mapped.toString().toHtmlEscaped());
    }
    return result;
}
QJsonObject DataLocation::migration()
{
    return QJsonDocument::fromJson(settings()->value("storage/migration").toString().toUtf8()).object();
}
bool DataLocation::setMigration(const QJsonObject& state, QString* error)
{
    auto config = settings();
    config->setValue("storage/migration", QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact)));
    return synced(*config, error);
}
bool DataLocation::migrationPending()
{
    auto job = migration();
    const auto phase = job.value("phase").toString();
    if (!QStringList{"requested", "waiting", "copying", "publishing"}.contains(phase)) return false;
    const auto helper = job.value("helper").toInteger();
    if (helper > 0 && !processAlive(helper, job.value("helperIdentity").toString())) {
        job.insert("phase", "failed"); job.insert("error", QStringLiteral("资料迁移进程已中断，当前资料目录保持，未建立空白库。"));
        setMigration(job); return false;
    }
    return true;
}
bool DataLocation::processAlive(qint64 pid, const QString& identity)
{
    if (pid <= 0) return false;
    const auto value = processIdentity(pid);
    return !value.isEmpty() && (identity.isEmpty() || identity == value);
}
QString DataLocation::processToken(qint64 pid) { return processIdentity(pid); }
QString DataLocation::registerClient(const QString& directory)
{
    const auto pid = QCoreApplication::applicationPid();
    const auto identity = processIdentity(pid);
    const auto id = QString::number(pid) + '-' + identity;
    auto config = settings();
    config->beginGroup("storage/clients/" + id);
    config->setValue("pid", pid); config->setValue("identity", identity);
    config->setValue("directory", clean(directory)); config->setValue("paused", "");
    config->endGroup(); config->sync();
    return id;
}
void DataLocation::unregisterClient(const QString& client)
{
    auto config = settings(); config->remove("storage/clients/" + client); config->sync();
}
void DataLocation::acknowledge(const QString& client, const QString& job)
{
    auto config = settings(); config->setValue("storage/clients/" + client + "/paused", job); config->sync();
}
bool DataLocation::clientsPaused(const QString& directory, const QString& job)
{
    auto config = settings(); config->beginGroup("storage/clients");
    for (const auto& id : config->childGroups()) {
        config->beginGroup(id);
        const bool alive = processAlive(config->value("pid").toLongLong(), config->value("identity").toString());
        const bool matches = clean(config->value("directory").toString()).compare(clean(directory), Qt::CaseInsensitive) == 0;
        const bool paused = config->value("paused").toString() == job;
        config->endGroup();
        if (!alive) config->remove(id);
        else if (matches && !paused) return false;
    }
    config->sync(); return true;
}

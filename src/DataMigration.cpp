#include "DataMigration.h"
#include "DataLocation.h"
#include "BackupManager.h"
#include "Database.h"
#include "ManagedStorage.h"
#include "SourceFile.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QThread>
#include <QTextStream>
#include <QUuid>
#include <QUrl>
#include <limits>

namespace {
void fail(QString* error, const QString& text) { if (error) *error = text; }
QString clean(const QString& path) { return QDir::cleanPath(QDir::fromNativeSeparators(path)); }
bool inside(const QString& path, const QString& root)
{
    return path.compare(root, Qt::CaseInsensitive) == 0 || path.startsWith(root + '/', Qt::CaseInsensitive);
}
QMap<QString, QByteArray> inventory(const QString& root, QString* error)
{
    QMap<QString, QByteArray> result;
    if (ManagedStorage::hasPathLink(root)) { fail(error, QStringLiteral("资料根目录出现链接，未继续处理。")); return {}; }
    QDirIterator iterator(root, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const auto info = iterator.fileInfo();
        if (info.isSymLink() || info.isJunction()) {
            fail(error, QStringLiteral("资料中含有链接或联接目录，未迁移：%1").arg(info.fileName())); return {};
        }
        if (!info.isFile()) continue;
        QFile file(info.absoluteFilePath());
        QCryptographicHash digest(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !digest.addData(&file)) {
            fail(error, QStringLiteral("无法核验资料文件：%1").arg(info.fileName())); return {};
        }
        result.insert(QDir(root).relativeFilePath(info.absoluteFilePath()), digest.result());
    }
    return result;
}
QString rewriteText(const QString& text, const QString& kind, const QString& from, const QString& to)
{
    QString result = DataLocation::rewriteHtml(text, from, to);
    // Markdown image/link destinations and CSS url() values can own local files.
    const QRegularExpression links(kind == "css" ? QStringLiteral(R"((url\(\s*["']?)([^"')]+))")
        : QStringLiteral(R"((!?\[[^\]]*\]\(\s*)([^)\s]+))"));
    auto matches = links.globalMatch(result);
    QList<QRegularExpressionMatch> values;
    while (matches.hasNext()) values.append(matches.next());
    for (auto i = values.crbegin(); i != values.crend(); ++i) {
        const QUrl url(i->captured(2));
        if (!url.isLocalFile()) continue;
        const auto mapped = DataLocation::remapUrl(url, from, to);
        if (mapped != url) result.replace(i->capturedStart(2), i->capturedLength(2), mapped.toString(QUrl::FullyEncoded));
    }
    return result;
}
QByteArray rewriteSource(const QByteArray& bytes, const QString& path, const QString& from, const QString& to)
{
    auto snapshot = SourceFile::decode(bytes);
    if (!snapshot) return bytes;
    const auto text = rewriteText(snapshot->text, QFileInfo(path).suffix().toLower(), from, to);
    return text == snapshot->text ? bytes : SourceFile::encode(text, *snapshot);
}
QJsonValue rewriteJson(const QJsonValue& value, const QString& key, const QString& from, const QString& to)
{
    if (value.isArray()) {
        QJsonArray result;
        for (const auto& child : value.toArray()) result.append(rewriteJson(child, key, from, to));
        return result;
    }
    if (value.isObject()) {
        auto result = value.toObject();
        for (auto i = result.begin(); i != result.end(); ++i) *i = rewriteJson(*i, i.key(), from, to);
        if (result.contains("sourceBytes") && result.contains("sourcePath")) {
            const auto bytes = QByteArray::fromBase64(result.value("sourceBytes").toString().toLatin1());
            result.insert("sourceBytes", QString::fromLatin1(rewriteSource(bytes, result.value("sourcePath").toString(), from, to).toBase64()));
        }
        return result;
    }
    if (!value.isString()) return value;
    const auto text = value.toString();
    if (key == "html") return DataLocation::rewriteHtml(text, from, to);
    if (key == "sourcePath" || key == "path" || key == "directory") return DataLocation::remapPath(text, from, to);
    return value;
}
bool run(QSqlQuery& query, QString* error)
{
    if (query.exec()) return true;
    fail(error, query.lastError().text()); return false;
}
bool rebaseDatabase(const QString& file, const QString& from, const QString& to, QString* error)
{
    const auto connection = "profile-relocate-" + QUuid::createUuid().toString(QUuid::Id128);
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(file);
        if (!db.open() || !db.transaction()) fail(error, db.lastError().text());
        else {
            ok = [&] {
                QSqlQuery notes(db);
                if (!notes.exec("SELECT id,html FROM notes")) { fail(error, notes.lastError().text()); return false; }
                while (notes.next()) {
                    const auto html = notes.value(1).toString();
                    const auto mapped = DataLocation::rewriteHtml(html, from, to);
                    if (mapped == html) continue;
                    QSqlQuery update(db);
                    update.prepare("UPDATE notes SET html=?,content_hash=?,body_revision=body_revision+1 WHERE id=?");
                    update.addBindValue(mapped); update.addBindValue(Database::contentHash(mapped)); update.addBindValue(notes.value(0));
                    if (!run(update, error)) return false;
                }
                for (const auto& table : QStringList{"linked_sources", "linked_folders", "import_sources", "import_folders", "style_projects", "managed_contents"}) {
                    const auto column = table == "style_projects" ? QString("root_path") : QString("source_path");
                    QSqlQuery read(db);
                    if (!read.exec("SELECT DISTINCT " + column + " FROM " + table)) { fail(error, read.lastError().text()); return false; }
                    QStringList paths;
                    while (read.next()) paths.append(read.value(0).toString());
                    for (const auto& path : paths) {
                        const auto mapped = DataLocation::remapPath(path, from, to);
                        if (mapped == path) continue;
                        QSqlQuery update(db); update.prepare("UPDATE " + table + " SET " + column + "=? WHERE " + column + "=?");
                        update.addBindValue(mapped); update.addBindValue(path);
                        if (!run(update, error)) return false;
                    }
                }
                for (const auto& table : QStringList{"note_versions", "note_templates", "recovery_drafts"}) {
                    const auto id = table == "recovery_drafts" ? QString("note_id") : QString("id");
                    QSqlQuery read(db);
                    if (!read.exec("SELECT " + id + ",payload FROM " + table)) { fail(error, read.lastError().text()); return false; }
                    while (read.next()) {
                        const auto packed = read.value(1).toByteArray();
                        if (packed.size() < 4) { fail(error, QStringLiteral("历史快照损坏，原库保持不变。")); return false; }
                        const quint64 size = (quint64(quint8(packed[0])) << 24) | (quint64(quint8(packed[1])) << 16) | (quint64(quint8(packed[2])) << 8) | quint8(packed[3]);
                        if (size > 64 * 1024 * 1024) { fail(error, QStringLiteral("历史快照超过迁移上限。")); return false; }
                        QJsonParseError parse;
                        const auto json = QJsonDocument::fromJson(qUncompress(packed), &parse);
                        if (parse.error != QJsonParseError::NoError || !json.isObject()) { fail(error, QStringLiteral("历史快照无法读取。")); return false; }
                        const auto changed = rewriteJson(json.object(), {}, from, to).toObject();
                        if (changed == json.object()) continue;
                        const auto bytes = QJsonDocument(changed).toJson(QJsonDocument::Compact);
                        QSqlQuery update(db);
                        update.prepare("UPDATE " + table + " SET payload=?" + (table == "note_versions" ? QString(",fingerprint=?") : QString()) + " WHERE " + id + "=?");
                        update.addBindValue(qCompress(bytes, 6));
                        if (table == "note_versions") update.addBindValue(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256));
                        update.addBindValue(read.value(0)); if (!run(update, error)) return false;
                    }
                }
                QSqlQuery roots(db);
                roots.prepare("SELECT value FROM settings WHERE key='linked/refreshRoots'");
                if (!run(roots, error)) return false;
                if (roots.next()) {
                    auto list = QJsonDocument::fromJson(roots.value(0).toString().toUtf8()).array();
                    for (auto i = list.begin(); i != list.end(); ++i) *i = DataLocation::remapPath(i->toString(), from, to);
                    QSqlQuery update(db); update.prepare("UPDATE settings SET value=? WHERE key='linked/refreshRoots'");
                    update.addBindValue(QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)));
                    if (!run(update, error)) return false;
                }
                QSqlQuery location(db);
                location.prepare("INSERT INTO settings(key,value) VALUES('storage/rootPath',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
                location.addBindValue(to); if (!run(location, error)) return false;
                QSqlQuery integrity(db);
                if (!integrity.exec("PRAGMA quick_check") || !integrity.next() || integrity.value(0).toString() != "ok") { fail(error, QStringLiteral("目标数据库完整性校验失败。")); return false; }
                if (!integrity.exec("PRAGMA foreign_key_check") || integrity.next()) { fail(error, QStringLiteral("目标资料关系校验失败。")); return false; }
                return true;
            }();
            if (ok) ok = db.commit(); else db.rollback();
            if (!ok && error && error->isEmpty()) *error = db.lastError().text();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}
bool rebaseFiles(const QString& directory, const QString& from, const QString& to, QString* error)
{
    // Backup snapshots stay historical. Their recovery reader resolves images
    // from the backup's own attachments/library payload.
    for (const auto& child : QStringList{"library", "ai-sessions", "write-recovery"}) {
        const auto root = QDir(directory).filePath(child);
        QDirIterator files(root, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const auto path = files.next(); const auto kind = QFileInfo(path).suffix().toLower();
            if (!QStringList{"md", "markdown", "html", "htm", "css", "json"}.contains(kind)) continue;
            QFile file(path);
            if (file.size() > 64 * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) { fail(error, QStringLiteral("无法读取内部文档：%1").arg(QFileInfo(path).fileName())); return false; }
            const auto bytes = file.readAll(); file.close();
            QByteArray changed;
            if (kind == "json") {
                const auto json = QJsonDocument::fromJson(bytes);
                if (!json.isObject()) continue;
                changed = QJsonDocument(rewriteJson(json.object(), {}, from, to).toObject()).toJson(QJsonDocument::Indented);
                if (QJsonDocument::fromJson(changed) == json) continue;
            } else changed = rewriteSource(bytes, path, from, to);
            if (changed == bytes) continue;
            QSaveFile save(path);
            if (!save.open(QIODevice::WriteOnly) || save.write(changed) != changed.size() || !save.commit()) { fail(error, QStringLiteral("内部文档路径更新失败：%1").arg(QFileInfo(path).fileName())); return false; }
        }
    }
    return true;
}
}

bool DataMigration::validateTarget(const QString& source, const QString& target, QString* error)
{
    if (error) error->clear();
    const auto old = QFileInfo(source).canonicalFilePath(); const auto next = clean(target);
    if (old.isEmpty() || !QFileInfo(QDir(old).filePath("notebook.sqlite3")).isFile()
        || !QDir::isAbsolutePath(next) || QDir(next).isRoot() || ManagedStorage::hasPathLink(source)
        || ManagedStorage::hasPathLink(next) || inside(next, old) || inside(old, next)
        || !QFileInfo(QFileInfo(next).absolutePath()).isDir()) {
        fail(error, QStringLiteral("请选择独立的资料文件夹，不能使用盘符根、链接、原目录或其上／下级。")); return false;
    }
    if (QFileInfo::exists(next) && (!QFileInfo(next).isDir() || !QDir(next).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())) {
        fail(error, QStringLiteral("目标文件夹不是空目录，未覆盖任何内容。")); return false;
    }
    return true;
}
bool DataMigration::repairReferences(const QString& directory, QString* error)
{
    const auto name = "profile-root-check-" + QUuid::createUuid().toString(QUuid::Id128);
    QString previous;
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("notebook.sqlite3"));
        if (db.open()) {
            QSqlQuery query(db);
            ok = query.exec("SELECT value FROM settings WHERE key='storage/rootPath'");
            if (ok && query.next()) previous = query.value(0).toString();
            if (ok && previous.isEmpty() && DataLocation::settings()->value("storage/previousDirectories").toStringList().isEmpty()) {
                query.prepare("INSERT INTO settings(key,value) VALUES('storage/rootPath',?)");
                query.addBindValue(directory); ok = query.exec();
                previous = directory;
            }
            if (!ok) fail(error, query.lastError().text());
        } else fail(error, db.lastError().text());
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    if (!ok) return false;
    if (previous.compare(directory, Qt::CaseInsensitive) == 0) return true;
    auto roots = previous.isEmpty() ? DataLocation::settings()->value("storage/previousDirectories").toStringList() : QStringList{previous};
    for (const auto& root : roots) {
        if (!QDir::isAbsolutePath(root) || QDir(root).isRoot()) { fail(error, QStringLiteral("备份中的资料根目录无效。")); return false; }
        if (!rebaseDatabase(QDir(directory).filePath("notebook.sqlite3"), root, directory, error)) return false;
    }
    return true;
}
QString DataMigration::prepare(const QString& source, const QString& target, qint64 ownerPid, QString* error)
{
    if (DataLocation::migrationPending()) { fail(error, QStringLiteral("已有资料迁移正在进行。")); return {}; }
    if (!validateTarget(source, target, error)) return {};
    if (DataLocation::current(error).compare(QFileInfo(source).canonicalFilePath(), Qt::CaseInsensitive) != 0) {
        fail(error, QStringLiteral("迁移来源不是当前配置的资料库。")); return {};
    }
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    QJsonObject job{{"id", id}, {"source", QFileInfo(source).canonicalFilePath()}, {"target", clean(target)},
                    {"owner", ownerPid}, {"phase", "requested"}, {"error", ""}};
    job.insert("ownerIdentity", DataLocation::processToken(ownerPid));
    const auto test = qApp->property("nocturneLocationSettingsFile").toString();
    if (!test.isEmpty() && qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") == 1) job.insert("testSettings", test);
    return DataLocation::setMigration(job, error) ? id : QString();
}
bool DataMigration::execute(const QString& id, QString* error)
{
    if (error) error->clear();
    auto job = DataLocation::migration();
    if (!QRegularExpression("^[0-9a-f]{32}$").match(id).hasMatch()
        || job.value("id").toString() != id || job.value("phase").toString() != "requested") {
        fail(error, QStringLiteral("迁移请求不存在或已处理。")); return false;
    }
    const auto source = job.value("source").toString(), target = job.value("target").toString();
    const auto stage = target + ".migration-" + id;
    bool ownsStage = false;
    auto state = [&](const QString& phase) { job.insert("phase", phase); return DataLocation::setMigration(job, error); };
    auto failed = [&](const QString& message) {
        if (ownsStage && !ManagedStorage::hasPathLink(stage) && QDir(stage).exists()) QDir(stage).removeRecursively();
        job.insert("phase", "failed"); job.insert("error", message); DataLocation::setMigration(job);
        fail(error, message); return false;
    };
    job.insert("helper", QCoreApplication::applicationPid());
    job.insert("helperIdentity", DataLocation::processToken(QCoreApplication::applicationPid()));
    if (!state("waiting")) return false;
    QElapsedTimer wait; wait.start();
    while (DataLocation::processAlive(job.value("owner").toInteger(), job.value("ownerIdentity").toString()) || !DataLocation::clientsPaused(source, id)) {
        const auto active = DataLocation::migration();
        if (active.value("id").toString() != id || active.value("phase").toString() == "failed")
            return failed(QStringLiteral("迁移已取消，原资料保持。"));
        if (wait.elapsed() > 120000) return failed(QStringLiteral("等待夜航保存或 MCP 释放资料超时，原资料保持不变。"));
        QThread::msleep(40);
    }
    const auto testSettings = job.value("testSettings").toString();
    QLockFile guard(testSettings.isEmpty() ? QDir::home().filePath("FeatherNotePrototype.lock")
        : QDir(QFileInfo(testSettings).absolutePath()).filePath("profile-migration.lock"));
    guard.setStaleLockTime(0);
    if (!guard.tryLock(5000)) return failed(QStringLiteral("夜航尚未释放资料锁，迁移未开始。"));
    if (!validateTarget(source, target, error)) return failed(error ? *error : QStringLiteral("目标目录无效。"));
    if (DataLocation::current(error).compare(source, Qt::CaseInsensitive) != 0) return failed(QStringLiteral("当前资料位置已经改变，未迁移旧请求。"));
    if (QFileInfo::exists(stage) || !QDir().mkpath(stage)) return failed(QStringLiteral("无法建立独立迁移工作目录。"));
    ownsStage = true;
    const auto backup = BackupManager(source, QDir(stage).filePath("backup")).create(BackupKind::Manual);
    if (!backup.success) return failed(QStringLiteral("迁移前一致性备份失败：") + backup.error);
    if (!state("copying")) return failed(QStringLiteral("无法保存迁移状态。"));
    QString issue;
    const auto before = inventory(source, &issue);
    if (!issue.isEmpty()) return failed(issue);
    qint64 total = 0;
    for (auto i = before.begin(); i != before.end(); ++i) total += QFileInfo(QDir(source).filePath(i.key())).size();
    const QStorageInfo volume(QFileInfo(target).absolutePath());
    if (volume.isValid() && volume.bytesAvailable() >= 0 && volume.bytesAvailable() < total + 64 * 1024 * 1024) return failed(QStringLiteral("目标磁盘可用空间不足。"));
    ContentCopyOptions options; options.maxFiles = std::numeric_limits<int>::max(); options.maxBytes = std::numeric_limits<qint64>::max(); options.skipGenerated = false;
    int count = 0; qint64 bytes = 0;
    const auto profile = QDir(stage).filePath("profile");
    if (!ManagedStorage::copyTree(source, profile, options, &count, &bytes, &issue)) return failed(issue);
    if (inventory(profile, &issue) != before || !issue.isEmpty() || inventory(source, &issue) != before) return failed(QStringLiteral("文件核验失败或源资料仍在变化，原库保持不变。"));
    if (!rebaseFiles(profile, source, target, &issue) || !rebaseDatabase(QDir(profile).filePath("notebook.sqlite3"), source, target, &issue)) return failed(issue);
    const auto newBackup = QDir(profile).filePath("backups/" + QFileInfo(backup.directory).fileName());
    if (!QDir().mkpath(QFileInfo(newBackup).absolutePath()) || !QDir().rename(backup.directory, newBackup)) return failed(QStringLiteral("无法保留迁移前备份。"));
    if (!state("publishing")) return failed(QStringLiteral("无法保存迁移状态。"));
    if (QDir(target).exists() && !QDir().rmdir(target)) return failed(QStringLiteral("目标目录已出现新文件，未覆盖。"));
    if (!QDir().rename(profile, target)) return failed(QStringLiteral("无法启用目标资料目录。"));
    if (!DataLocation::configure(target, &issue, source)) return failed(issue);
    // Clients remain paused until validation and cleanup finish.
    if (inventory(source, &issue) != before || !issue.isEmpty()) {
        job.insert("error", QStringLiteral("新目录已启用，但源目录出现新变化，已保留旧资料待核对。"));
    } else if (!QDir(source).removeRecursively()) {
        job.insert("error", QStringLiteral("新目录已启用，旧目录仍有被占用的文件，未完全清理。"));
    }
    QDir(stage).removeRecursively();
    job.insert("files", count); job.insert("bytes", bytes);
    if (!state("complete")) return false;
    return true;
}
int DataMigration::runHelper(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments(); const auto index = args.indexOf("--migrate-data");
    const auto test = args.indexOf("--location-settings");
    if (test >= 0) {
        if (qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") != 1 || test + 1 >= args.size()) return 2;
        app.setProperty("nocturneLocationSettingsFile", args[test + 1]);
    }
    QString error;
    QString id;
    const auto direct = args.indexOf("--relocate-data-to");
    if (direct >= 0 && direct + 1 < args.size()) {
        const auto source = DataLocation::current(&error);
        if (!source.isEmpty()) id = prepare(source, args[direct + 1], 0, &error);
    } else if (index >= 0 && index + 1 < args.size()) id = args[index + 1];
    if (id.isEmpty()) { QTextStream(stderr) << error << Qt::endl; return 2; }
    const bool ok = execute(id, &error);
    const auto job = DataLocation::migration();
    if (!args.contains("--no-restart")) {
        QStringList restart;
        if (!job.value("testSettings").toString().isEmpty()) restart = {"--test-profile", "--location-settings", job.value("testSettings").toString()};
        QProcess::startDetached(app.applicationFilePath(), restart, app.applicationDirPath());
    }
    QTextStream(stdout) << QJsonDocument(job).toJson(QJsonDocument::Compact) << Qt::endl;
    return ok ? 0 : 1;
}

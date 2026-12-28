#include "DataLocation.h"
#include "DataMigration.h"
#include "Database.h"
#include "StyleLibrary.h"
#include "WorkspaceStore.h"
#include "MemoryLibrary.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QProcess>
#include <QProcessEnvironment>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QThread>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("NocturneTests");
    app.setApplicationName("DataLocationTest");
    QTemporaryDir workspace;
    app.setProperty("nocturneLocationSettingsFile", workspace.filePath("location.ini"));
    const auto source = workspace.filePath("old-profile");
    const auto target = workspace.filePath("用户选择的档案");
    app.setProperty("nocturneDataDirectory", source);
    bool ok = true;
    auto check = [&](bool value, const char* message) {
        if (!value) { std::cerr << "FAIL: " << message << '\n'; ok = false; }
    };
    auto write = [&](const QString& path, const QByteArray& bytes) {
        QDir().mkpath(QFileInfo(path).absolutePath()); QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    QString error;
    qint64 note = 0, folder = 0;
    QString project, library, memory;
    {
        Database db;
        check(db.open(&error), "fixture database opens");
        write(QDir(source).filePath("attachments/picture.png"), "picture");
        folder = db.createFolder("目录", &error);
        const auto url = QUrl::fromLocalFile(QDir(source).filePath("attachments/picture.png")).toString();
        note = db.createNote("正文", "<p><b>保留格式</b><img src=\"" + url + "\"></p>", "保留格式", &error, folder);
        WorkspaceStore history(db);
        check(history.capture(note, "迁移前", &error, true), "history fixture saves");
        check(history.saveTemplate("模板", *history.snapshot(note), &error) > 0, "template fixture saves");
        check(history.saveDraft(note, *history.snapshot(note), &error), "draft fixture saves");
        const auto external = workspace.filePath("external/index.html");
        write(external, "<html>External</html>");
        StyleLibraryStore styles(db);
        library = styles.ensureLibrary(&error);
        check(styles.setEnabled(library, true, &error), "share isolated web library");
        MemoryLibraryStore knowledge(db);
        const auto group = knowledge.ensureCodexLibrary(&error);
        check(group && knowledge.setEnabled(group->id, true, &error), "share isolated document library");
        if (group) memory = group->id;
        const auto raw = workspace.filePath("web/index.html");
        write(raw, "<html><img src='assets/a.png'></html>");
        write(workspace.filePath("web/assets/a.png"), "asset");
        StyleProjectInput input{"网页", QFileInfo(raw).absolutePath(), "index.html"};
        input.storage = StorageMode::Managed;
        project = styles.addProject(library, input, &error);
        check(!project.isEmpty(), "managed webpage fixture saves");
        check(!styles.addProject(library, {"外部", QFileInfo(external).absolutePath(), "index.html"}).isEmpty(), "external project fixture saves");
    }
    check(DataLocation::configure(source, &error), "location config saves");
    check(DataLocation::current(&error) == QDir::cleanPath(source), "configured location resolves");
    write(QDir(target).filePath("do-not-overwrite.txt"), "user file");
    check(!DataMigration::validateTarget(source, target, &error), "nonempty destination refused");
    check(!DataMigration::validateTarget(source, source + "/child", &error), "nested destination refused");
    check(QFile::remove(QDir(target).filePath("do-not-overwrite.txt")) && QDir().rmdir(target), "owned invalid fixture removes");
    {
        const auto connection = "migration-failure-fixture";
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(QDir(source).filePath("notebook.sqlite3"));
            check(db.open(), "failure fixture opens");
            QSqlQuery read(db); read.exec("SELECT id,payload FROM note_versions ORDER BY id LIMIT 1");
            check(read.next(), "history for failure fixture exists");
            const auto version = read.value(0); const auto payload = read.value(1);
            QSqlQuery corrupt(db); corrupt.prepare("UPDATE note_versions SET payload=? WHERE id=?");
            corrupt.addBindValue(QByteArray("broken")); corrupt.addBindValue(version); check(corrupt.exec(), "inject isolated malformed history");
            db.close();
            const auto failedTarget = workspace.filePath("failed-profile");
            const auto failedJob = DataMigration::prepare(source, failedTarget, 0, &error);
            check(!failedJob.isEmpty() && !DataMigration::execute(failedJob, &error)
                && QDir(source).exists() && !QDir(failedTarget).exists() && DataLocation::current() == source,
                "failed reference conversion keeps original data and configuration");
            check(db.open(), "reopen failure fixture");
            QSqlQuery restore(db); restore.prepare("UPDATE note_versions SET payload=? WHERE id=?");
            restore.addBindValue(payload); restore.addBindValue(version); check(restore.exec(), "restore owned history fixture");
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }
    QProcess webPeer, memoryPeer;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("NOCTURNE_ALLOW_TEST_PROFILE", "1"); environment.insert("QT_QPA_PLATFORM", "offscreen");
    auto request = [&](QProcess& peer, int id, const QString& method, const QJsonObject& params) {
        peer.write(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}).toJson(QJsonDocument::Compact) + '\n');
        QByteArray response;
        while (!response.contains('\n') && peer.waitForReadyRead(10000)) response += peer.readAllStandardOutput();
        const auto result = QJsonDocument::fromJson(response).object();
        check(result.value("id").toInt() == id && !result.contains("error"), "real MCP protocol replies");
        return result.value("result").toObject();
    };
    for (auto* peer : {&webPeer, &memoryPeer}) {
        peer->setProcessEnvironment(environment);
        peer->start(QCoreApplication::applicationDirPath() + (app.arguments().contains("--bridge")?"/NocturneMcp.exe":"/Nocturne.exe"),
            {"--mcp", peer == &webPeer ? "--style-library" : "--library", peer == &webPeer ? library : memory,
                "--location-settings", workspace.filePath("location.ini")});
        check(peer->waitForStarted(3000), "isolated MCP peer starts");
        request(*peer, 1, "initialize", {{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
            {"clientInfo", QJsonObject{{"name", "DataMigrationTest"}, {"version", "1"}}}});
    }
    const auto webPid = webPeer.processId(), memoryPid = memoryPeer.processId();
    const auto job = DataMigration::prepare(source, target, 0, &error);
    check(!job.isEmpty(), "migration job prepares");
    if (job.isEmpty()) return 1;
    check(DataMigration::execute(job, &error), "complete profile migration succeeds");
    if (!error.isEmpty()) std::cerr << error.toStdString() << '\n';
    check(!QDir(source).exists() && QFileInfo(QDir(target).filePath("notebook.sqlite3")).isFile(), "old folder removed only after destination ready");
    check(DataLocation::current(&error) == QDir::cleanPath(target), "new location persists");
    check(DataLocation::mapPath(QDir(source).filePath("attachments/picture.png")) == QDir(target).filePath("attachments/picture.png"), "old owned references resolve to new root");
    check(DataLocation::mapPath(source + "-other/file") == source + "-other/file", "directory boundary respected");
    const auto originalLink = QUrl::fromLocalFile(QDir(source).filePath("library/has space.md"));
    auto anchor = originalLink; anchor.setQuery("view=full"); anchor.setFragment("section-two");
    const auto mappedLink = DataLocation::remapUrl(anchor, source, target);
    check(mappedLink.query() == "view=full" && mappedLink.fragment() == "section-two"
        && mappedLink.toString(QUrl::FullyEncoded).contains("%20"), "resource relocation preserves anchors, query and escaped spaces");
    int attempts = 0;
    for (auto* peer : {&webPeer, &memoryPeer}) {
        QJsonObject reply;
        do {
            QThread::msleep(300);
            reply = request(*peer, 2 + attempts++, "tools/call", {{"name", "read_guide"}, {"arguments", QJsonObject{}}});
        } while (reply.value("isError").toBool() && attempts < 12);
        check(!reply.value("isError").toBool() && !reply.value("content").toArray().isEmpty(), "same live MCP connection resumes on new directory");
    }
    check(webPeer.processId() == webPid && memoryPeer.processId() == memoryPid, "MCP migration does not restart either connection");
    webPeer.closeWriteChannel(); memoryPeer.closeWriteChannel();
    check(webPeer.waitForFinished(4000) && memoryPeer.waitForFinished(4000), "MCP peers exit normally");
    app.setProperty("nocturneDataDirectory", target);
    {
        Database db;
        check(db.open(&error), "migrated database reopens");
        const auto saved = db.note(note);
        check(saved && saved->folderId == folder && saved->plainText == "保留格式" && saved->html.contains("<b>")
            && !saved->html.contains(source), "note identity, text, format and image location preserved");
        WorkspaceStore history(db);
        auto versions = history.versions(note);
        check(!versions.isEmpty() && !history.version(versions.first().id)->note.html.contains(source), "history image references migrate");
        check(!history.templates().isEmpty() && !history.drafts().isEmpty(), "templates and recovery drafts preserved");
        auto p = StyleLibraryStore(db).project(library, project);
        check(p && p->storage == StorageMode::Managed && p->root.startsWith(target)
            && QFileInfo(QDir(p->root).filePath("assets/a.png")).isFile(), "webpage and assets stay managed");
        check(!QDir(QDir(target).filePath("backups")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(), "consistent backup exists on destination");
    }
    check(QDir().rename(target, target + "-unavailable"), "simulate disconnected storage");
    check(DataLocation::current(&error).isEmpty() && !QDir(source).exists(), "missing configured directory never recreates an empty old profile");
    std::cout << (ok ? "PASS" : "FAIL") << ": configured profile migration\n";
    return ok ? 0 : 1;
}

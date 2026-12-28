#include "ManagedStorage.h"
#include "StyleLibrary.h"
#include "WorkspaceStore.h"
#include "BackupManager.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QUrl>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("NocturneTests");
    app.setApplicationName("Storage-" + QUuid::createUuid().toString(QUuid::Id128));
    QTemporaryDir profile, source;
    app.setProperty("nocturneDataDirectory", profile.path());
    bool ok = true;
    auto check = [&](bool value, const char* message) {
        if (!value) { std::cerr << "FAIL: " << message << '\n'; ok = false; }
    };
    auto write = [](const QString& path, const QByteArray& data) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    auto read = [](const QString& path) {
        QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QString error;
    qint64 previousNote = 0;
    {
        Database previous;
        check(previous.open(&error), "prepare previous schema");
        previousNote = previous.createNote("existing", "<p>keep</p>", "keep");
        QSqlQuery query(QSqlDatabase::database(QSqlDatabase::connectionNames().first()));
        check(query.exec("DROP TABLE managed_contents") && query.exec("PRAGMA user_version=9"),
              "prepare exact v9 storage schema");
    }
    Database db;
    check(db.open(&error), "database opens");
    ManagedStorage storage(db);
    check(db.note(previousNote) && db.note(previousNote)->plainText == "keep", "v9 migration preserves notes");
    check(write(source.filePath("web/index.html"), "<img src='assets/picture.png'>"), "web fixture");
    write(source.filePath("web/assets/picture.png"), "image-bytes");
    write(source.filePath("web/node_modules/unused.js"), "dependency");
    StyleLibraryStore styles(db);
    const auto library = styles.ensureLibrary(&error);
    StyleProjectInput input{"saved", source.filePath("web"), "index.html"};
    input.storage = StorageMode::Managed;
    const auto project = styles.addProject(library, input, &error);
    check(!project.isEmpty(), "managed project registers");
    auto p = styles.project(library, project);
    if (!p) return 1;
    check(p->storage == StorageMode::Managed && p->root != input.root,
          "managed ownership is recorded");
    check(read(QDir(p->root).filePath("assets/picture.png")) == "image-bytes",
          "relative web assets preserved");
    check(!QFile::exists(QDir(p->root).filePath("node_modules/unused.js")), "dependencies excluded");
    write(QDir(p->root).filePath("index.html"), "user-edited-copy");
    check(styles.addProject(library, input, &error) == project
          && read(QDir(p->root).filePath("index.html")) == "user-edited-copy",
          "repeat preserves edited copy and project identity");
    StyleProjectInput linked{"linked", source.filePath("other"), "index.html"};
    write(QDir(linked.root).filePath("index.html"), "linked");
    const auto linkedId = styles.addProject(library, linked, &error);
    const auto assetId = styles.addAsset(library, linkedId, "index.html", "entry", "source");
    check(styles.preserveProject(library, linkedId, &error), "existing project can be preserved");
    check(styles.project(library, linkedId)->storage == StorageMode::Managed
          && styles.assets(library, linkedId).first().id == assetId,
          "conversion preserves identity and asset registrations");
    check(styles.addProject(library, {"forbidden", profile.path()}, &error).isEmpty(),
          "database root remains inaccessible");
    const auto unmanaged = QDir(profile.path()).filePath("library/websites/fake");
    QDir().mkpath(unmanaged);
    check(styles.addProject(library, {"forged", unmanaged}, &error).isEmpty(),
          "unowned data subdirectories cannot be registered");
    write(source.filePath("docs/readme.md"), "# Original\n![diagram](images/a.png)");
    write(source.filePath("docs/images/a.png"), "diagram");
    const auto docs = storage.preserve(source.filePath("docs"), ContentKind::Documents, {}, &error);
    check(docs.has_value(), "document directory preserved");
    if (!docs) return 1;
    check(storage.containing(QDir(docs->path).filePath("readme.md")).has_value(),
          "document file ownership resolves");
    check(!storage.preserve(profile.path(), ContentKind::Documents, {}, &error),
          "cannot recursively import own data");
    const auto originalFile = source.filePath("single/report.md");
    write(originalFile, "# Single\r\n![pic](images/pic.png)\r\n");
    write(source.filePath("single/images/pic.png"), "single-picture");
    const auto single = storage.preserve(originalFile, ContentKind::Documents,
        {source.filePath("single/images/pic.png")}, &error);
    check(single && read(QDir(QFileInfo(single->path).absolutePath()).filePath("images/pic.png")) == "single-picture",
          "single document keeps relative image resources");
    write(source.filePath("single/outside.md"), "outside");
    check(!storage.preserve(source.filePath("single/outside.md"), ContentKind::Documents,
        {source.filePath("web/index.html")}, &error), "single-file resource outside parent is rejected");
    check(!storage.fromSource(source.filePath("single/outside.md"), ContentKind::Documents),
          "failed copy publishes no record");
    ContentCopyOptions small;
    small.maxFiles = 1;
    int copied = 0; qint64 copiedBytes = 0;
    check(!ManagedStorage::copyTree(source.filePath("docs"), profile.filePath("limited"), small,
        &copied, &copiedBytes, &error), "copy file limit is enforced");
    bool duplicate = false;
    const auto folder = db.ensureLinkedFolder(source.filePath("docs"), "docs", 0, &error);
    const auto note = db.linkNote(source.filePath("docs/readme.md"), QByteArray("before"), "md", "linked doc",
        "<p><img src=\"" + QUrl::fromLocalFile(source.filePath("docs/images/a.png")).toString() + "\"></p>",
        "old", folder, &duplicate, &error);
    WorkspaceStore workspace(db);
    check(workspace.setRefreshRoot(source.filePath("docs"), true, &error), "document refresh scope records");
    int remapped = 0;
    check(workspace.preserveFolder(folder, &error, &remapped) && remapped == 1
        && workspace.linkedFolderPath(folder) == docs->path
        && db.linkedSource(note)->sourcePath == QDir(docs->path).filePath("readme.md")
        && workspace.refreshRootPaths().contains(docs->path)
        && !workspace.refreshRootPaths().contains(source.filePath("docs")),
        "existing document group keeps ids and moves its exact refresh scope");
    check(db.note(note)->html.contains(QUrl::fromLocalFile(QDir(docs->path).filePath("images/a.png")).toString())
        && db.note(note)->contentHash == Database::contentHash(db.note(note)->html),
        "converted group rebases cached images before its first open or backup");
    const auto manual = BackupManager(profile.path()).create(BackupKind::Manual);
    check(manual.success, "backup succeeds with managed contents");
    const auto webRelative = QDir(profile.path()).relativeFilePath(p->root);
    const auto docRelative = QDir(profile.path()).relativeFilePath(docs->path);
    check(read(QDir(manual.directory).filePath(webRelative + "/index.html")) == "user-edited-copy"
          && read(QDir(manual.directory).filePath(docRelative + "/images/a.png")) == "diagram",
          "backup includes web, documents, and their assets");
#ifdef Q_OS_WIN
    QTemporaryDir outside;
    write(outside.filePath("keep.txt"), "private");
    const auto script = profile.filePath("junction.ps1");
    write(script, "param([string]$LinkPath,[string]$TargetPath,[switch]$Remove)\n"
        "if($Remove){Remove-Item -LiteralPath $LinkPath -ErrorAction Stop}"
        "else{New-Item -ItemType Junction -Path $LinkPath -Target $TargetPath -ErrorAction Stop | Out-Null}\n");
    const auto link = QDir(p->root).filePath("external");
    QProcess junction;
    junction.start(QStandardPaths::findExecutable("pwsh"), {"-NoProfile", "-File", script,
        "-LinkPath", link, "-TargetPath", outside.path()});
    check(junction.waitForFinished(10000) && junction.exitCode() == 0, "isolated junction creates");
    check(!BackupManager(profile.path()).create(BackupKind::Manual).success,
          "backup rejects a managed directory junction instead of following it");
    check(!storage.containing(QDir(link).filePath("keep.txt")), "junction is never classified as owned");
    junction.start(QStandardPaths::findExecutable("pwsh"), {"-NoProfile", "-File", script, "-LinkPath", link, "-Remove"});
    check(junction.waitForFinished(10000) && junction.exitCode() == 0 && read(outside.filePath("keep.txt")) == "private",
          "owned junction removed while target is preserved");
#endif
    check(QDir(source.filePath("web")).removeRecursively()
          && QDir(source.filePath("docs")).removeRecursively(), "remove isolated originals");
    check(!StyleLibraryStore::resolve(p->root, "index.html").isEmpty()
          && read(QDir(docs->path).filePath("readme.md")).startsWith("# Original"),
          "saved contents survive deletion of original directories");
    check(styles.addProject(library, input, &error) == project,
          "repeat registration still finds saved copy after source deletion");
    std::cout << (ok ? "Managed storage passed\n" : "Managed storage failed\n");
    return ok ? 0 : 1;
}

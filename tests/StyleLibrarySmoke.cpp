#include "StyleLibrary.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setOrganizationName("NocturneTests");
  app.setApplicationName("Styles-" +
                         QUuid::createUuid().toString(QUuid::Id128));
  QTemporaryDir data(QDir::tempPath() + "/NocturneStyles-" +
                     QUuid::createUuid().toString(QUuid::Id128) + "-XXXXXX"),
      files, outside;
  app.setProperty("nocturneDataDirectory", data.path());
  bool ok = true;
  auto check = [&](bool value, const char *text) {
    if (!value) {
      std::cerr << text << std::endl;
      ok = false;
    }
  };
  auto write = [](const QString &path, const QByteArray &bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
  };
  write(files.filePath("index.html"), "<html><body>demo</body></html>");
  write(files.filePath("main.js"), "window.demo=true;");
  write(outside.filePath("secret.txt"), "PRIVATE");
  const auto linkScript = files.filePath("junction.ps1");
  write(linkScript,
        "param([string]$LinkPath,[string]$TargetPath,[switch]$Remove)\nif($"
        "Remove){Remove-Item -LiteralPath $LinkPath -ErrorAction "
        "Stop}else{New-Item -ItemType Junction -Path $LinkPath -Target "
        "$TargetPath -ErrorAction Stop | Out-Null}\n");
  QProcess junction;
  junction.start(QStandardPaths::findExecutable("pwsh"),
                 {"-NoProfile", "-File", linkScript, "-LinkPath",
                  files.filePath("linked"), "-TargetPath", outside.path()});
  check(junction.waitForFinished(10000) && junction.exitCode() == 0,
        "create isolated junction");
  check(StyleLibraryStore::resolve(files.path(), "linked/secret.txt").isEmpty(),
        "junction traversal blocked");
  junction.start(QStandardPaths::findExecutable("pwsh"),
                 {"-NoProfile", "-File", linkScript, "-LinkPath",
                  files.filePath("linked"), "-Remove"});
  check(junction.waitForFinished(10000) && junction.exitCode() == 0,
        "remove owned junction");
  check(QFile::exists(outside.filePath("secret.txt")),
        "junction target preserved");
  QString error;
  qint64 note = 0;
  {
    Database previous;
    check(previous.open(&error), "prepare v8 database");
    note = previous.createNote("existing", "<p>keep</p>", "keep");
    QSqlQuery legacy(
        QSqlDatabase::database(QSqlDatabase::connectionNames().first()));
    for (const auto &sql :
         QStringList{"DROP TABLE style_assets", "DROP TABLE style_projects",
                     "DROP TABLE style_libraries", "PRAGMA user_version=8"})
      check(legacy.exec(sql), "prepare exact previous schema");
  }
  Database db;
  check(db.open(&error), "database");
  StyleLibraryStore store(db);
  check(db.note(note) && db.note(note)->plainText == "keep",
        "v8 migration preserves existing note");
  const auto library = store.ensureLibrary(&error);
  check(!library.isEmpty() && library == store.ensureLibrary(&error),
        "library idempotency");
  check(store.addProject(library, {"unsafe", data.path()}, &error).isEmpty(),
        "daily data directory excluded");
  const auto materialProject =
      store.addProject(library, {"素材", outside.path()}, &error);
  check(!materialProject.isEmpty(), "material-only group");
  const auto project =
      store.addProject(library, {"测试", files.path(), "index.html"}, &error);
  check(!project.isEmpty(), "register project");
  check(store.addProject(library, {"再次关联", files.path(), "index.html"},
                         &error) == project,
        "same source reuses project");
  auto value = store.project(library, project, &error);
  check(value && value->stage == FrontendStage::Reference,
        "initial reference stage");
  value->stage = FrontendStage::InProgress;
  value->description = "work";
  check(store.updateProject(*value, &error), "stage save");
  value = store.project(library, project);
  check(value && value->stage == FrontendStage::InProgress, "stage persisted");
  value->stage = FrontendStage::Ready;
  check(store.updateProject(*value, &error), "confirm frontend ready");
  check(!store.project(library, project)->stale, "fresh confirmation");
  write(files.filePath("main.js"), "window.demo=false;");
  check(store.project(library, project)->stale,
        "dependency change marks stale");
  check(!frontendStage("unknown"), "unknown stage rejected");
  check(StyleLibraryStore::resolve(files.path(), "../secret.txt").isEmpty(),
        "traversal blocked");
  check(StyleLibraryStore::resolve(files.path(), outside.filePath("secret.txt"))
            .isEmpty(),
        "absolute path blocked");
  check(store
            .addAsset(library, project, "../secret.txt", "bad", "image", {},
                      &error)
            .isEmpty(),
        "invalid asset blocked");
  const auto asset = store.addAsset(library, project, "main.js", "script",
                                    "source", {}, &error);
  check(!asset.isEmpty(), "source asset");
  check(store.addAsset(library, project, "main.js", "again", "source", {},
                       &error) == asset,
        "asset idempotency");
  check(!store.project("another-library", project), "library isolation");
  check(store.setEnabled(library, true, &error), "share on");
  auto response =
      StyleLibraryMcp::callTool(db, library, "read_source",
                                {{"project_id", project}, {"path", "main.js"}});
  check(!response.value("isError").toBool(), "MCP source read");
  const auto traversal = StyleLibraryMcp::callTool(
      db, library, "read_source", {{"project_id", project}, {"path", "../secret.txt"}});
  const auto missing = StyleLibraryMcp::callTool(
      db, library, "read_source", {{"project_id", project}, {"path", "missing.txt"}});
  auto errorText = [](const QJsonObject& result) {
    return result.value("content").toArray().first().toObject().value("text").toString();
  };
  check(traversal.value("isError").toBool() && missing.value("isError").toBool(),
        "MCP rejects traversal and missing files");
  check(errorText(traversal).contains(QStringLiteral("父级路径"))
            && errorText(missing).contains(QStringLiteral("不存在"))
            && errorText(traversal) != errorText(missing),
        "MCP distinguishes path rejection from missing project files");
  {
    QTemporaryDir incoming;
    write(incoming.filePath("index.html"), "<!doctype html><title>Incoming</title>");
    write(incoming.filePath("image.png"), QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/lR8AAAAASUVORK5CYII="));
    const QJsonObject registration{{"name", "Incoming"}, {"root", incoming.path()},
        {"entry", "index.html"}, {"description", "saved through MCP"}, {"stage", "ready"}, {"storage", "managed"}};
    auto payload = [](const QJsonObject& result) {
      return QJsonDocument::fromJson(result.value("content").toArray().first().toObject()
          .value("text").toString().toUtf8()).object();
    };
    const auto before = store.projects(library).size();
    const auto registered = StyleLibraryMcp::callTool(db, library, "register_project", registration);
    check(!registered.value("isError").toBool(), "MCP registers a complete project");
    const auto result = payload(registered);
    const auto id = result.value("project").toObject().value("id").toString();
    const auto saved = store.project(library, id);
    check(result.value("created").toBool() && saved && saved->description == "saved through MCP"
        && saved->stage == FrontendStage::Ready && !saved->stale && saved->storage == StorageMode::Managed
        && saved->root != incoming.path() && store.projects(library).size() == before + 1,
        "MCP registration persists stage and description atomically");
    auto repeated = registration;
    repeated.insert("name", "do not overwrite");
    repeated.insert("description", "do not overwrite");
    repeated.insert("entry", "./index.html");
    const auto retry = payload(StyleLibraryMcp::callTool(db, library, "register_project", repeated));
    check(!retry.value("created").toBool() && retry.value("project").toObject().value("id").toString() == id
        && store.projects(library).size() == before + 1 && store.project(library, id)->description == saved->description,
        "equivalent project retry preserves user metadata");
    const QJsonObject assetArgs{{"project_id", id}, {"path", "image.png"}, {"name", "Image"}, {"kind", "image"}};
    const auto assetResult = StyleLibraryMcp::callTool(db, library, "register_asset", assetArgs);
    check(!assetResult.value("isError").toBool() && payload(assetResult).value("created").toBool()
        && store.assets(library, id).size() == 1, "MCP registers an asset in its project");
    const auto assetRetry = payload(StyleLibraryMcp::callTool(db, library, "register_asset", assetArgs));
    check(!assetRetry.value("created").toBool() && store.assets(library, id).size() == 1, "MCP asset retry is idempotent");
    check(StyleLibraryMcp::callTool(db, library, "register_asset",
        {{"project_id", id}, {"path", "../secret.txt"}}).value("isError").toBool(), "asset registration rejects traversal");
    check(StyleLibraryMcp::callTool(db, library, "register_asset",
        {{"project_id", "outside-project"}, {"path", "image.png"}}).value("isError").toBool(), "asset registration is scoped");
    auto invalid = registration;
    invalid.insert("entry", "main.js");
    check(StyleLibraryMcp::callTool(db, library, "register_project", invalid).value("isError").toBool()
        && store.projects(library).size() == before + 1, "invalid entry leaves no partial project");
    invalid = registration;
    invalid.insert("stage", "finished-backend");
    check(StyleLibraryMcp::callTool(db, library, "register_project", invalid).value("isError").toBool(), "unknown stage rejected");
    QTemporaryDir materialOnly;
    invalid = registration;
    invalid.insert("root", materialOnly.path());
    invalid.insert("entry", "");
    check(StyleLibraryMcp::callTool(db, library, "register_project", invalid).value("isError").toBool()
        && store.projects(library).size() == before + 1, "failed ready confirmation leaves no partial registration");
    write(incoming.filePath("text.txt"), "source text");
    check(StyleLibraryMcp::callTool(db, library, "register_asset",
        {{"project_id", id}, {"path", "text.txt"}, {"kind", "image"}}).value("isError").toBool()
        && store.assets(library, id).size() == 1, "image registration rejects non-image files");
    invalid = registration;
    invalid.insert("root", data.path());
    check(StyleLibraryMcp::callTool(db, library, "register_project", invalid).value("isError").toBool(), "registration cannot expose the daily profile");
    check(store.setEnabled(library, false, &error), "disable registration scope");
    check(StyleLibraryMcp::callTool(db, library, "register_project", registration).value("isError").toBool()
        && StyleLibraryMcp::callTool(db, library, "register_asset", assetArgs).value("isError").toBool(),
        "revoked library rejects registrations");
    store.setEnabled(library, true, &error);
    check(QFile::exists(incoming.filePath("index.html")) && QFile::exists(incoming.filePath("image.png"))
        && db.note(note)->plainText == "keep", "registration preserves sources and notes");
    store.removeProject(library, id, &error);
  }
  check(StyleLibraryMcp::callTool(db, library, "list_projects",
                                  {{"unsupported", true}})
            .value("isError")
            .toBool(),
        "unknown argument rejected");
  check(store.setEnabled(library, false, &error), "share off");
  check(StyleLibraryMcp::callTool(db, library, "list_projects", {})
            .value("isError")
            .toBool(),
        "revocation enforced");
  check(store.removeProject(library, project, &error), "remove registration");
  check(QFile::exists(files.filePath("index.html")), "source preserved");
  check(db.note(note) && db.note(note)->plainText == "keep", "notes unchanged");
  const int fixture = app.arguments().indexOf("--export-fixture");
  bool created = false;
  const QString exampleRoot =
      QCoreApplication::applicationDirPath() + "/style-examples/moonbay";
  const auto example =
      store.ensureExample(library, exampleRoot, &error, &created);
  check(!example.isEmpty() && created, "example created atomically");
  auto edited = store.project(library, example);
  edited->description = "user edited";
  check(store.updateProject(*edited, &error), "custom example description");
  created = true;
  check(store.ensureExample(library, exampleRoot, &error, &created) ==
                example &&
            !created &&
            store.project(library, example)->description == "user edited",
        "repeat setup preserves user metadata");
  if (ok && fixture > 0 && fixture + 1 < app.arguments().size() &&
      qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") == 1) {
    for (const auto &p : store.projects(library))
      store.removeProject(library, p.id, &error);
    const auto id = store.ensureExample(library,
                                        QCoreApplication::applicationDirPath() +
                                            "/style-examples/moonbay",
                                        &error);
    check(!id.isEmpty(), "MCP fixture example");
    store.setEnabled(library, true, &error);
    auto p = store.project(library, id);
    p->stage = FrontendStage::Ready;
    check(store.updateProject(*p, &error), "MCP fixture readiness");
    QSqlQuery checkpoint(
        QSqlDatabase::database(QSqlDatabase::connectionNames().first()));
    check(checkpoint.exec("PRAGMA wal_checkpoint(TRUNCATE)"),
          "fixture checkpoint");
    checkpoint.finish();
    const QString target = app.arguments()[fixture + 1];
    check(QDir(target).exists() &&
              !QFile::exists(QDir(target).filePath("notebook.sqlite3")),
          "new fixture destination");
    check(QFile::copy(QDir(data.path()).filePath("notebook.sqlite3"),
                      QDir(target).filePath("notebook.sqlite3")),
          "fixture copy");
    QFile info(QDir(target).filePath("scope.json"));
    info.open(QIODevice::WriteOnly);
    info.write(
        QJsonDocument(QJsonObject{{"libraryId", library}, {"projectId", id}})
            .toJson());
  }
  std::cout << (ok ? "Style library tests passed"
                   : "Style library tests failed")
            << std::endl;
  return ok ? 0 : 1;
}

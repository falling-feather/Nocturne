#include "Database.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QString>
#include <QUuid>

#include <iostream>

namespace {

bool check(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool execSql(QSqlQuery& query, const QString& sql, const char* message)
{
    if (query.exec(sql))
        return true;
    std::cerr << "FAIL: " << message << ": "
              << query.lastError().text().toStdString() << '\n';
    return false;
}

bool seedLegacyDatabase(const QString& dataDirectory)
{
    if (!QDir().mkpath(dataDirectory)) {
        std::cerr << "FAIL: legacy data directory creates\n";
        return false;
    }

    const QString connectionName = QStringLiteral("legacy-seed-%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool ok = true;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                          connectionName);
        database.setDatabaseName(QDir(dataDirectory).filePath(
            QStringLiteral("notebook.sqlite3")));
        if (!database.open()) {
            std::cerr << "FAIL: legacy database opens: "
                      << database.lastError().text().toStdString() << '\n';
            ok = false;
        } else {
            QSqlQuery query(database);
            ok &= execSql(query,
                          QStringLiteral(
                              "CREATE TABLE notes ("
                              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                              "title TEXT NOT NULL DEFAULT '',"
                              "html TEXT NOT NULL DEFAULT '',"
                              "plain_text TEXT NOT NULL DEFAULT '',"
                              "created_at TEXT NOT NULL,"
                              "updated_at TEXT NOT NULL,"
                              "deleted_at TEXT NULL)"),
                          "legacy notes table creates");
            ok &= execSql(query,
                          QStringLiteral(
                              "CREATE TABLE todos ("
                              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                              "text TEXT NOT NULL,"
                              "done INTEGER NOT NULL DEFAULT 0,"
                              "due_at TEXT NULL,"
                              "sort_order INTEGER NOT NULL DEFAULT 0)"),
                          "legacy todos table creates");
            ok &= execSql(query,
                          QStringLiteral(
                              "CREATE TABLE settings ("
                              "key TEXT PRIMARY KEY, value TEXT NOT NULL DEFAULT '')"),
                          "legacy settings table creates");
            ok &= execSql(query,
                          QStringLiteral(
                              "INSERT INTO notes(title, html, plain_text, created_at, updated_at) "
                              "VALUES('旧笔记', '<p>旧正文</p>', '旧正文', "
                              "'2026-08-30T00:00:00.000Z', '2026-08-30T00:00:00.000Z')"),
                          "legacy note seeds");
            ok &= execSql(query,
                          QStringLiteral(
                              "INSERT INTO settings(key, value) "
                              "VALUES('quick_note', '迁移便签内容')"),
                          "legacy quick note seeds");
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("FeatherNoteTests"));
    QCoreApplication::setApplicationName(
        QStringLiteral("Persistence-%1")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

    bool ok = true;
    const QString testDataDirectory = QStandardPaths::writableLocation(
        QStandardPaths::AppLocalDataLocation);
    ok &= seedLegacyDatabase(testDataDirectory);
    const QDir profile(testDataDirectory);
    const QDir backups(profile.filePath("backups"));
    QFile attachment(profile.filePath("attachments/sample.txt"));
    ok &= check(profile.mkpath("attachments") && attachment.open(QIODevice::WriteOnly)
                    && attachment.write("original") == 8, "seed legacy attachment");
    attachment.close();
    // A failed backup must leave even an unversioned legacy database recoverable.
    {
        QFile blocker(backups.path());
        if (!check(blocker.open(QIODevice::WriteOnly | QIODevice::NewOnly), "block backup location"))
            return 1;
        blocker.close();
        Database blocked;
        QString reason;
        ok &= check(!blocked.open(&reason) && !reason.isEmpty(), "refuse migration without a backup");
        ok &= check(blocker.remove(), "remove only the test-owned blocker");
    }

    qint64 editedNoteId = 0;
    qint64 stickyId = 0;
    qint64 secondStickyId = 0;
    qint64 collectedNoteId = 0;
    {
        Database database;
        QString error;
        ok &= check(database.open(&error), "legacy database migrates and opens");
        const auto snapshots = backups.entryList({"NocturneBackup-manual-*"}, QDir::Dirs);
        ok &= check(snapshots.size() == 1, "create exactly one snapshot before migration");
        if (snapshots.size() == 1) {
            const QDir copy(backups.filePath(snapshots.front()));
            QFile file(copy.filePath("attachments/sample.txt"));
            ok &= check(file.open(QIODevice::ReadOnly) && file.readAll() == "original",
                        "upgrade snapshot keeps attachment bytes");
            {
                auto old = QSqlDatabase::addDatabase("QSQLITE", "beforeUpgrade");
                old.setConnectOptions("QSQLITE_OPEN_READONLY");
                old.setDatabaseName(copy.filePath("notebook.sqlite3"));
                ok &= check(old.open(), "pre-upgrade snapshot opens");
                QSqlQuery q(old);
                ok &= check(q.exec("SELECT html FROM notes WHERE id=1") && q.next()
                             && q.value(0).toString()=="<p>旧正文</p>", "snapshot retains legacy HTML");
                ok &= check(q.exec("SELECT value FROM settings WHERE key='quick_note'") && q.next()
                             && q.value(0).toString()=="迁移便签内容", "snapshot precedes sticky migration");
            }
            QSqlDatabase::removeDatabase("beforeUpgrade");
        }
        if (!ok) {
            std::cerr << error.toStdString() << '\n';
            return 1;
        }

        const QList<NoteSummary> migrated = database.listNoteSummaries(QString(), &error);
        ok &= check(migrated.size() == 2,
                    "legacy note and quick note migrate into summary list");
        ok &= check(database.listNoteSummaries(QStringLiteral("旧正文"), &error).size() == 1,
                    "summary search finds legacy body without returning bodies");

        const auto migratedSticky = database.stickyNote(&error);
        ok &= check(migratedSticky.has_value()
                        && migratedSticky->plainText == QStringLiteral("迁移便签内容")
                        && migratedSticky->kind == QStringLiteral("sticky"),
                    "legacy quick note becomes a first-class sticky note");
        stickyId = migratedSticky.has_value() ? migratedSticky->id : 0;

        const auto legacySearch = database.listNoteSummaries(QStringLiteral("旧笔记"), &error);
        ok &= check(legacySearch.size() == 1, "legacy title remains searchable");
        const auto legacyNote = legacySearch.isEmpty()
            ? std::optional<NoteRecord>()
            : database.note(legacySearch.first().id, &error);
        ok &= check(legacyNote.has_value()
                        && legacyNote->contentHash.size() == 32
                        && legacyNote->bodyRevision == 1
                        && legacyNote->excerpt.contains(QStringLiteral("旧正文")),
                    "migration backfills hash, revision and excerpt");

        editedNoteId = database.createNote(QStringLiteral("空白"),
                                           QStringLiteral("<p><br></p>"),
                                           QString(),
                                           &error);
        ok &= check(editedNoteId > 0,
                    "null QString is normalized before SQLite binding");

        ok &= check(database.updateNote(editedNoteId,
                                        QStringLiteral("游戏灵感"),
                                        QStringLiteral("<p><b>飞行城市原型</b></p>"),
                                        QStringLiteral("飞行城市原型"),
                                        &error),
                    "note body updates");
        const auto bodyUpdated = database.note(editedNoteId, &error);
        ok &= check(bodyUpdated.has_value()
                        && bodyUpdated->plainText == QStringLiteral("飞行城市原型")
                        && bodyUpdated->bodyRevision == 2
                        && bodyUpdated->contentHash.size() == 32,
                    "body update increments revision and refreshes hash");

        ok &= check(database.renameNote(editedNoteId,
                                        QStringLiteral("天空城构想"),
                                        &error),
                    "note renames without rewriting body");
        const auto renamed = database.note(editedNoteId, &error);
        ok &= check(renamed.has_value()
                        && renamed->title == QStringLiteral("天空城构想")
                        && renamed->bodyRevision == 2,
                    "metadata rename preserves body revision");
        ok &= check(database.listNoteSummaries(QStringLiteral("飞行"), &error).size() == 1,
                    "short Chinese search falls back and finds note");
        ok &= check(database.listNoteSummaries(QStringLiteral("飞行城市"), &error).size() == 1,
                    "trigram-capable search finds Chinese substring");
        const auto unicodeId = database.createNote("🌔航", "<p>星🌔航线</p>", "星🌔航线", &error);
        ok &= check(unicodeId > 0 && database.listNoteSummaries("🌔航", &error).size() == 1
                        && database.listNoteSummaries("星🌔航", &error).size() == 1,
                    "two Unicode characters need a short search even with a surrogate pair");
        ok &= check(database.softDeleteNote(unicodeId, &error), "temporary search entry goes to trash");
        const QString prefix = QStringLiteral("开头 ") + QString(176, QChar(u'字'));
        const QString excerptBody = QStringLiteral(" \n\t开头 \t\r\n") + prefix.mid(3) + QStringLiteral("🌔航后续");
        const auto excerptId = database.createNote("边界摘要", excerptBody, excerptBody, &error);
        const auto excerptRecord = database.note(excerptId, &error);
        ok &= check(excerptRecord && excerptRecord->excerpt == prefix && excerptRecord->plainText == excerptBody,
                    "excerpt normalizes whitespace without splitting a surrogate pair or editing the body");
        ok &= check(database.softDeleteNote(excerptId, &error), "temporary excerpt entry goes to trash");

        const qint64 folderId = database.createFolder(QStringLiteral("游戏设计"), &error);
        ok &= check(folderId > 0, "folder creates");
        ok &= check(database.moveNoteToFolder(editedNoteId, folderId, &error),
                    "note moves to folder");
        const QList<NoteSummary> folderNotes = database.listNoteSummaries(
            QString(), &error, folderId);
        ok &= check(folderNotes.size() == 1 && folderNotes.first().id == editedNoteId,
                    "folder filter returns only assigned note");
        ok &= check(database.renameFolder(folderId, QStringLiteral("玩法构想"), &error),
                    "folder renames");
        const QList<FolderRecord> folders = database.listFolders(&error);
        ok &= check(folders.size() == 1
                        && folders.first().name == QStringLiteral("玩法构想"),
                    "renamed folder round-trips");
        ok &= check(database.deleteFolder(folderId, &error), "folder deletes");
        const auto unfiled = database.note(editedNoteId, &error);
        ok &= check(unfiled.has_value() && unfiled->folderId == 0,
                    "deleting folder safely unfiles note");

        const qint64 savedStickyId = database.saveStickyNote(
            QStringLiteral("迁移后的第二版便签"), &error);
        ok &= check(savedStickyId == stickyId, "sticky save reuses migrated note");
        ok &= check(database.quickNote(&error) == QStringLiteral("迁移后的第二版便签"),
                    "compatibility quick-note reader uses note table");
        ok &= check(database.saveQuickNote(QStringLiteral("兼容接口第三版"), &error),
                    "compatibility quick-note writer uses note table");

        secondStickyId = database.saveStickyNote(
            0, QStringLiteral("第二枚独立便签"), &error);
        if (secondStickyId <= 0)
            std::cerr << "FAIL detail: second sticky save: "
                      << error.toStdString() << '\n';
        ok &= check(secondStickyId > 0 && secondStickyId != stickyId,
                    "a second sticky creates an independent note row");
        ok &= check(database.saveStickyNote(
                        secondStickyId,
                        QStringLiteral("第二枚便签的独立修改"),
                        &error) == secondStickyId,
                    "sticky updates target the requested row");
        const auto firstStickyAfterSecondSave = database.note(stickyId, &error);
        const auto secondStickyAfterSave = database.note(secondStickyId, &error);
        ok &= check(firstStickyAfterSecondSave.has_value()
                        && firstStickyAfterSecondSave->plainText
                            == QStringLiteral("兼容接口第三版")
                        && secondStickyAfterSave.has_value()
                        && secondStickyAfterSave->plainText
                            == QStringLiteral("第二枚便签的独立修改"),
                    "saving one sticky leaves the other unchanged");

        const qint64 collectedFolderId = database.createFolder(
            QStringLiteral("灵感合册"), &error);
        collectedNoteId = database.collectStickyNotes(
            QList<qint64>{secondStickyId, stickyId},
            QStringLiteral("潮汐关卡拾遗"),
            collectedFolderId,
            &error);
        if (collectedNoteId <= 0)
            std::cerr << "FAIL detail: collect stickies: "
                      << error.toStdString() << '\n';
        const auto collected = database.note(collectedNoteId, &error);
        ok &= check(collectedFolderId > 0 && collectedNoteId > 0
                        && collected.has_value()
                        && collected->kind == QStringLiteral("note")
                        && collected->folderId == collectedFolderId,
                    "selected stickies collect into a regular note in the target folder");
        ok &= check(collected.has_value()
                        && collected->plainText.indexOf(
                               QStringLiteral("第二枚便签的独立修改"))
                            < collected->plainText.indexOf(
                                QStringLiteral("兼容接口第三版"))
                        && collected->html.contains(
                            QStringLiteral("data-nocturne-source-id=\"%1\"")
                                .arg(secondStickyId))
                        && collected->html.contains(
                            QStringLiteral("data-nocturne-source-id=\"%1\"")
                                .arg(stickyId)),
                    "collection preserves chosen order and embeds source provenance");
        const QList<NoteSourceRecord> sourceRecords = database.noteSources(
            collectedNoteId, &error);
        ok &= check(sourceRecords.size() == 2
                        && sourceRecords.at(0).sourceNoteId == secondStickyId
                        && sourceRecords.at(0).sourceKind == QStringLiteral("sticky")
                        && sourceRecords.at(1).sourceNoteId == stickyId
                        && sourceRecords.at(0).sourceUpdatedAt.isValid(),
                    "collection stores durable ordered provenance outside editable HTML");
        const QList<NoteSummary> collectedSearch = database.listNoteSummaries(
            QStringLiteral("第二枚便签的独立修改"), &error);
        bool collectedIsSearchable = false;
        for (const NoteSummary &summary : collectedSearch)
            collectedIsSearchable |= summary.id == collectedNoteId;
        ok &= check(collectedIsSearchable,
                    "collected plain text is immediately searchable");
        ok &= check(database.note(stickyId, &error).has_value()
                        && database.note(secondStickyId, &error).has_value(),
                    "collecting is non-destructive and preserves source stickies");

        const qint64 todoId = database.createTodo(QStringLiteral("画概念图"), &error);
        ok &= check(todoId > 0, "todo creates");
        ok &= check(database.updateTodoDone(todoId, true, &error), "todo completes");
        const auto todos = database.listTodos(&error);
        ok &= check(todos.size() == 1 && todos.first().done,
                    "todo state round-trips");

        ok &= check(database.softDeleteNote(editedNoteId, &error),
                    "note soft-deletes");
        ok &= check(!database.note(editedNoteId, &error).has_value(),
                    "deleted note is hidden");
    }

    {
        Database reopened;
        QString error;
        ok &= check(reopened.open(&error), "migrated database reopens idempotently");
        const auto sticky = reopened.stickyNote(&error);
        ok &= check(sticky.has_value()
                        && sticky->id == stickyId
                        && sticky->plainText == QStringLiteral("兼容接口第三版"),
                    "sticky note survives restart");
        const auto secondSticky = reopened.note(secondStickyId, &error);
        ok &= check(secondSticky.has_value()
                        && secondSticky->kind == QStringLiteral("sticky")
                        && secondSticky->plainText
                            == QStringLiteral("第二枚便签的独立修改"),
                    "multiple sticky notes survive restart independently");
        const auto collected = reopened.note(collectedNoteId, &error);
        ok &= check(collected.has_value()
                        && collected->title == QStringLiteral("潮汐关卡拾遗")
                        && collected->kind == QStringLiteral("note"),
                    "collected regular note survives restart");
        const QList<FolderRecord> reopenedFolders = reopened.listFolders(&error);
        ok &= check(reopenedFolders.size() == 1
                        && reopenedFolders.first().name == QStringLiteral("灵感合册"),
                    "deleted working folder stays gone while collection folder survives");
        ok &= check(reopened.listTodos(&error).size() == 1,
                    "todo survives restart");
    }

    ok &= check(backups.entryList({"NocturneBackup-manual-*"}, QDir::Dirs).size() == 1,
                "reopening the current schema does not duplicate the upgrade backup");
    const QString normalizedTestPath = QDir::cleanPath(testDataDirectory);
    const QString normalizedTestRoot = QDir::cleanPath(
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    if (!normalizedTestPath.isEmpty()
        && normalizedTestPath.contains(QStringLiteral("qttest"), Qt::CaseInsensitive)
        && normalizedTestPath.startsWith(normalizedTestRoot)) {
        QDir(testDataDirectory).removeRecursively();
    }

    if (!ok)
        return 1;
    std::cout << "PASS: persistence, migration, grouping and sticky smoke test\n";
    return 0;
}

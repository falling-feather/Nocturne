#include "BackupManager.h"
#include "Database.h"
#include "StorageSpace.h"
#include "WorkspaceStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <iostream>
#include <memory>

namespace {
bool writeFile(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    app.setOrganizationName("NocturneTests");
    app.setApplicationName("Space-" + QUuid::createUuid().toString(QUuid::Id128));
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    const auto root = temp.filePath("资料 #1 %25");
    app.setProperty("nocturneDataDirectory", root);
    bool ok = true;
    QString error;
    auto check = [&](bool condition, const char* name) {
        if (!condition) {
            std::cerr << "FAIL: " << name << " " << error.toStdString() << '\n';
            ok = false;
        }
    };

    check(!Database::compactStorage(root, &error) && !QFileInfo::exists(root),
          "maintenance cannot create an empty library");
    Database db;
    if (!db.open(&error)) return 1;
    WorkspaceStore history(db);
    const auto note = db.createNote("live", "<b>开场</b>", "开场", &error);
    check(db.updateNote(note, "live", "<p>潮汐航线</p>", "潮汐航线", &error), "edit creates history");
    const auto original = db.note(note);
    const auto versions = history.versions(note);
    QString body;
    for (int i = 0; i < 12000; ++i)
        body += QStringLiteral("记录%1 的临时片段，搜索和回收。\n").arg(i);
    const auto trash = db.createNote("trash", "<p>" + body + "</p>", body, &error);
    check(db.softDeleteNote(trash, &error), "trash fixture saves");
    const auto details = StorageSpace::inspect(root);
    check(details.activeNotes == 1 && details.deletedNotes == 1
              && details.historyBytes == history.historyBytes() && details.historyBytes > 0,
          "usage distinguishes live notes, recoverable content and history");

    const auto path = QDir(root).filePath("notebook.sqlite3");
    const auto connection = QUuid::createUuid().toString();
    {
        auto peer = QSqlDatabase::addDatabase("QSQLITE", connection);
        peer.setDatabaseName(path);
        if (!peer.open()) return 1;
        QSqlQuery q(peer);
        // Reproduce the old all-row rebuild, including recycled documents.
        const bool hasFts = q.exec("SELECT 1 FROM sqlite_master WHERE name='notes_fts'") && q.next();
        q.finish();
        if (hasFts)
            check(q.exec("INSERT INTO notes_fts(notes_fts) VALUES('rebuild')"), "seed old search segments");
        q.finish();
        check(q.exec("PRAGMA wal_checkpoint(TRUNCATE)"), "checkpoint for like-for-like measurement");
        q.finish();
        const auto before = QFileInfo(path).size();
        check(Database::compactStorage(root, &error), "reclaim unused pages on a second connection");
        const auto after = QFileInfo(path).size();
        std::cout << "database logical before=" << before << " after=" << after << '\n';
        if (hasFts) {
            check(after < before, "obsolete index entries release pages");
            check(q.exec("SELECT COUNT(*) FROM notes_fts WHERE notes_fts MATCH '临时片段'")
                      && q.next() && q.value(0).toInt() == 0,
                  "the search index omits recycled text");
            q.finish();
            check(q.exec("DROP TRIGGER notes_fts_ai"), "simulate an incomplete index setup");
            const auto missed = db.createNote("未建索引", "<p>重新找到</p>", "重新找到", &error);
            check(missed > 0 && db.listNoteSummaries("重新找到").isEmpty(), "reproduce a missing search entry");
            Database reopened;
            check(reopened.open(&error) && reopened.listNoteSummaries("重新找到").size() == 1,
                  "opening an incomplete index restores affected search entries");
            check(q.exec("SELECT COUNT(*) FROM notes_fts WHERE notes_fts MATCH '临时片段'")
                      && q.next() && q.value(0).toInt() == 0,
                  "rebuilding a partial index never reindexes trash");
            q.finish();
        }
        check(q.exec("PRAGMA quick_check") && q.next() && q.value(0).toString() == "ok",
              "compacted database passes quick_check");
        q.finish();
        check(q.exec("PRAGMA foreign_key_check") && !q.next(), "foreign keys survive compaction");
        q.finish();
        check(q.exec("BEGIN IMMEDIATE"), "simulate another writer");
        check(!Database::compactStorage(root, &error) && !error.isEmpty(), "busy maintenance reports a conflict");
        check(q.exec("ROLLBACK"), "release second writer");
    }
    QSqlDatabase::removeDatabase(connection);
    const auto current = db.note(note);
    check(original && current && current->html == original->html && current->bodyRevision == original->bodyRevision
              && db.listNoteSummaries("潮汐航").size() == 1, "live body, revision and search are preserved");
    check(!versions.isEmpty() && history.versions(note).size() == versions.size()
              && history.version(versions.last().id) && history.version(versions.last().id)->note.plainText == "开场",
          "previous versions stay readable");
    check(history.restoreDeleted(trash, &error) && db.note(trash) && db.note(trash)->plainText == body
              && db.listNoteSummaries("临时片段").size() == 1, "restoring trash also restores search");

    const QByteArray bytes = QByteArray("sample-attachment\n").repeated(70000);
    const QString name = "attachments/图片.png";
    const QString live = QDir(root).filePath(name);
    check(QDir(root).mkpath("attachments") && writeFile(live, bytes), "large attachment fixture");
    BackupManager manager(root);
    const auto snap = manager.create(BackupKind::Manual);
    check(snap.success && snap.created, "backup completed");
    if (!snap.created) return 1;
    const auto copy = QDir(snap.directory).filePath(name);
    const auto databaseCopy = QDir(snap.directory).filePath("notebook.sqlite3");
    const auto dbBytes = readFile(databaseCopy);
    const auto unrelated = QDir(manager.backupRoot()).filePath("unrelated.bin");
    check(writeFile(unrelated, bytes) && writeFile(copy, bytes), "legacy uncompressed fixture");
    const auto initial = StorageSpace::inspect(root);
    check(initial.manual == 1 && initial.automatic == 0 && initial.attachments.logical == bytes.size()
              && initial.backups.logical >= bytes.size() * 2 + dbBytes.size(), "space is attributed to the right categories");
    qint64 processed = 0;
    const auto compressed = StorageSpace::compressFiles(root, StorageSpace::Scope::Backups,
        [&](qint64 bytes) { processed += bytes; });
    check(!initial.canCompress || processed == initial.backups.eligible,
          "progress accounts only for eligible files in the selected scope");
    const auto final = StorageSpace::inspect(root);
    if (initial.canCompress && initial.backups.eligible > 0)
        check(compressed.saved > 0 && final.backups.disk < initial.backups.disk,
              "existing eligible backups use less space after transparent compression");
    check((!initial.canCompress || compressed.skipped == 0) && final.total().logical == initial.total().logical
              && final.backups.disk == initial.backups.disk - compressed.saved
              && final.attachments.disk == initial.attachments.disk,
          "disk savings exclude live attachments");
    check(StorageSpace::compressFiles(root, StorageSpace::Scope::Backups).changed == 0,
          "repeated compression is idempotent");
    check(!dbBytes.isEmpty() && dbBytes == readFile(databaseCopy) && readFile(copy) == bytes
              && readFile(unrelated) == bytes, "snapshot bytes stay identical");
    const auto includeImages = StorageSpace::compressFiles(root, StorageSpace::Scope::BackupsAndImages);
    check(readFile(live) == bytes && (!initial.canCompress || !initial.attachments.eligible || includeImages.saved > 0),
          "opt-in image compression leaves the original PNG bytes intact");
    check(writeFile(live, "edited") && readFile(copy) == bytes, "backups remain independent from live files");
    if (initial.canCompress && initial.attachments.eligible > 0) {
        const QString first = QDir(root).filePath("attachments/first.png");
        const QString second = QDir(root).filePath("attachments/second.png");
        check(writeFile(first, bytes) && writeFile(second, bytes), "cancellation fixture");
        StorageSpace::Compression partial;
        auto worker = std::unique_ptr<QThread>(QThread::create([&] {
            partial = StorageSpace::compressFiles(root, StorageSpace::Scope::BackupsAndImages,
                [](qint64) { QThread::currentThread()->requestInterruption(); });
        }));
        worker->start();
        worker->wait();
        check(partial.cancelled && partial.changed == 1 && readFile(first) == bytes && readFile(second) == bytes,
              "stopping between files leaves all bytes readable");
        const auto rest = StorageSpace::compressFiles(root, StorageSpace::Scope::BackupsAndImages);
        check(!rest.cancelled && rest.changed == 1, "continuation skips already-compressed files");
    }
    std::cout << "backup logical=" << final.backups.logical << " disk=" << final.backups.disk
              << " saved=" << compressed.saved << '\n';
    return ok ? 0 : 1;
}

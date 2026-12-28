#include "MetadataStore.h"
#include "MemoryLibrary.h"
#include "WorkspaceStore.h"
#include <QCoreApplication>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("NocturneTests");
    app.setApplicationName("MetadataTest");
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir profile;
    app.setProperty("nocturneDataDirectory", profile.path());
    bool ok = true;
    auto check = [&](bool value, const char *message) {
        if (!value)
        {
            ok = false;
            std::cerr << "FAIL METADATA: " << message << '\n';
        }
    };
    QString error;
    qint64 legacy = 0;
    {
        Database db;
        check(db.open(&error), "new schema opens");
        legacy = db.createNote("legacy", "<p>Keep body</p>", "Keep body", &error);
        auto raw = QSqlDatabase::addDatabase("QSQLITE", "legacy-fixture");
        raw.setDatabaseName(profile.filePath("notebook.sqlite3"));
        check(raw.open(), "legacy fixture opens");
        QSqlQuery q(raw);
        for (const auto *sql : {"DROP TABLE item_relations", "DROP TABLE note_attributes",
                                "DROP TABLE folder_attributes", "PRAGMA user_version=10"})
            check(q.exec(sql), "legacy v10 fixture restores schema");
        raw.close();
        raw = {};
        QSqlDatabase::removeDatabase("legacy-fixture");
    }
    Database db;
    check(db.open(&error), "v10 migrates to v11");
    MetadataStore metadata(db);
    check(db.note(legacy) && db.note(legacy)->plainText == "Keep body" && !db.note(legacy)->metadata.stage,
          "migration retains legacy content and leaves attributes unset");
    check(db.listNoteSummaries("Keep body").size() == 1,
          "metadata-only migration preserves full-text search");
    const auto root = db.createFolder("Project", &error), child = db.createFolder("Docs", &error, root),
               other = db.createFolder("Other", &error);
    const auto note = db.createNote("note", "<p>Body</p>", "Body", &error, child);
    const auto revision = db.note(note)->bodyRevision;
    check(metadata.setAttributes({ItemKind::Folder, root},
                                 {WorkStage::InProgress, MaterialPurpose::OwnProject}, &error),
          "project attributes save");
    auto resolve = [&] {
        return MetadataResolver(db.listFolders()).resolve(db.note(note)->metadata, db.note(note)->folderId);
    };
    check(resolve().stage == WorkStage::InProgress && resolve().purpose == MaterialPurpose::OwnProject &&
              resolve().stageFolder == root,
          "nested note inherits each project attribute");
    check(metadata.setAttributes({ItemKind::Note, note}, {WorkStage::Completed, {}}, &error) &&
              resolve().stage == WorkStage::Completed && resolve().purpose == MaterialPurpose::OwnProject,
          "single field override retains independent inheritance");
    check(metadata.setAttributes({ItemKind::Note, note}, {WorkStage::Unspecified, {}}, &error) &&
              resolve().stage == WorkStage::Unspecified,
          "explicit unset stops inheritance");
    check(metadata.setAttributes({ItemKind::Note, note}, {}, &error) &&
              resolve().stage == WorkStage::InProgress,
          "clearing overrides resumes inheritance");
    metadata.setAttributes({ItemKind::Folder, other}, {WorkStage::Idea, MaterialPurpose::ReferenceProject},
                           &error);
    check(db.moveFolder(child, other, &error) && resolve().stage == WorkStage::Idea &&
              resolve().purpose == MaterialPurpose::ReferenceProject,
          "moving groups changes inheritance without rewriting notes");
    check(db.note(note)->bodyRevision == revision && WorkspaceStore(db).versions(note).isEmpty(),
          "metadata edits never create body revisions or history");
    check(!metadata.setAttributes({ItemKind::Note, note}, {WorkStage(999), {}}, &error) &&
              resolve().stage == WorkStage::Idea,
          "invalid metadata is rejected atomically");
    check(!metadata.setAttributes({ItemKind::Folder, 999999}, {WorkStage::Completed, {}}, &error),
          "missing attribute target is rejected");
    check(metadata.setRelation({ItemKind::Note, note}, {ItemKind::Folder, root}, true, &error) &&
              metadata.setRelation({ItemKind::Folder, root}, {ItemKind::Note, note}, true, &error) &&
              metadata.relations().size() == 1,
          "undirected links are canonical and idempotent");
    check(!metadata.setRelation({ItemKind::Note, note}, {ItemKind::Note, note}, true, &error) &&
              metadata.relations().size() == 1,
          "self relations are rejected");
    db.softDeleteNote(note, &error);
    check(metadata.relations().isEmpty(), "deleted notes disappear from relations");
    WorkspaceStore(db).restoreDeleted(note, &error);
    check(metadata.relations().size() == 1, "restoration retains earlier associations");
    check(metadata.setRelation({ItemKind::Note, note}, {ItemKind::Folder, root}, false, &error) &&
              metadata.relations().isEmpty(),
          "relations can be removed individually");
    MetadataFilter filter{WorkStage::Idea, MaterialPurpose::ReferenceProject};
    {
        QSqlDatabase connection;
        for (const auto &name : QSqlDatabase::connectionNames())
        {
            auto candidate = QSqlDatabase::database(name, false);
            if (candidate.isOpen() && candidate.databaseName() == profile.filePath("notebook.sqlite3"))
                connection = candidate;
        }
        QSqlQuery batch(connection);
        const auto previous = metadata.attributes({ItemKind::Folder, other});
        check(batch.exec("BEGIN IMMEDIATE"), "batch transaction begins");
        check(metadata.setAttributes({ItemKind::Folder, other}, {WorkStage::Completed, previous.purpose},
                                     &error),
              "attribute save joins an existing batch transaction");
        check(metadata.setAttributes({ItemKind::Folder, other}, {WorkStage::Completed, previous.purpose},
                                     &error),
              "unchanged attribute save retains the outer transaction");
        check(batch.exec("ROLLBACK") &&
                  metadata.attributes({ItemKind::Folder, other}).stage == previous.stage,
              "outer rollback restores all nested attribute saves");
    }
    check(filter.matches(resolve()), "stage and purpose filters intersect");
    filter.stage = WorkStage::Completed;
    check(!filter.matches(resolve()), "mismatched stage is excluded");
    {
        MemoryLibraryStore memory(db);
        const auto library = memory.ensureCodexLibrary(&error);
        check(library.has_value(), "classified memory library provisions");
        qint64 shelf = 0, knowledge = 0;
        if (library)
        {
            for (const auto &folder : db.listFolders())
                if (folder.parentId == library->rootId)
                {
                    if (folder.name == QStringLiteral("资料架")) shelf = folder.id;
                    if (folder.name == QStringLiteral("知识库")) knowledge = folder.id;
                }
            check(shelf > 0, "memory provisions an external resource shelf alongside projects and knowledge");
            const auto beforeGuide = db.note(library->guideId)->html;
            check(shelf && db.deleteFolder(shelf, &error) && memory.ensureSections(library->id, &error),
                  "existing two-section library can add the missing shelf");
            for (const auto &folder : db.listFolders())
                if (folder.parentId == library->rootId && folder.name == QStringLiteral("资料架")) shelf = folder.id;
            check(db.note(library->guideId)->html == beforeGuide && memory.library(library->id)->generation == library->generation,
                  "classification upgrade preserves guide content and sharing permissions");
            MemoryProject external;
            external.folderId = shelf;
            external.stage = "completed";
            check(!memory.saveProject(library->id, external, &error), "external shelf cannot become an owned project");
            external.folderId = knowledge;
            check(!memory.saveProject(library->id, external, &error), "reusable knowledge cannot become an owned project");
            const auto reference = db.createFolder("external tutorial", &error, shelf);
            external.folderId = reference;
            check(memory.setEnabled(library->id, true, &error) && memory.registrationAllowed(library->id, reference) &&
                      !memory.saveProject(library->id, external, &error),
                  "shelf descendants accept documents but reject project progress");
            check(memory.projects(library->id).size() == 1, "reference material leaves the owned project overview unchanged");
            for (const auto &name : QSqlDatabase::connectionNames())
            {
                auto connection = QSqlDatabase::database(name, false);
                if (connection.databaseName() != profile.filePath("notebook.sqlite3")) continue;
                QSqlQuery fixture(connection);
                fixture.prepare("INSERT INTO memory_projects(library_id,folder_id,stage,next_action,blocker,evidence_id,verified_at,fingerprint) "
                    "SELECT library_id,?,stage,next_action,blocker,evidence_id,verified_at,fingerprint FROM memory_projects WHERE library_id=? LIMIT 1");
                fixture.addBindValue(reference); fixture.addBindValue(library->id);
                check(fixture.exec(), "legacy misplaced progress fixture inserts");
                check(memory.projects(library->id).size() == 1, "legacy shelf progress is hidden without promoting the resource");
                fixture.prepare("SELECT COUNT(*) FROM memory_projects WHERE library_id=?");fixture.addBindValue(library->id);
                check(fixture.exec() && fixture.next() && fixture.value(0).toInt() == 2,
                      "classification preserves historical progress rows instead of deleting them");
                fixture.finish();
                break;
            }
            const auto count = db.listFolders().size();
            check(memory.ensureCodexLibrary(&error).has_value() && db.listFolders().size() == count,
                  "three-section provisioning is idempotent");
        }
    }
    std::cerr << (ok ? "PASS" : "FAIL") << ": metadata, migration and relationships\n";
    return ok ? 0 : 1;
}

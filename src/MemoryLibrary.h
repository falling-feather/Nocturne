#pragma once
#include "Database.h"
#include "ManagedStorage.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QSqlDatabase>

struct MemoryLibraryRecord
{
    QString id;
    qint64 rootId = 0;
    qint64 guideId = 0;
    QString name;
    bool enabled = false;
    int generation = 0;
    bool imagesEnabled = false;
};
struct MemoryProject
{
    qint64 folderId = 0;
    QString name, stage, nextAction, blocker;
    qint64 evidenceId = 0;
    QString verifiedAt, fingerprint;
    bool stale = true;
    int noteCount = 0;
    QString currentFingerprint;
};
struct MemoryGroup
{
    qint64 id = 0, parentId = 0;
    QString name;
    bool created = false;
};
struct MemoryFolderImport
{
    MemoryGroup group;
    QString source, path;
    StorageMode storage = StorageMode::Managed;
    int imported = 0, skipped = 0;
    QStringList errors;
};
enum class MemorySection { Projects, Shelf, Knowledge };
struct MemorySectionInfo
{
    MemorySection kind;
    QString key, name, description;
};
class MemoryLibraryStore
{
public:
    explicit MemoryLibraryStore(Database& db)
        : m_database(db)
    {
    }
    static bool initialize(QSqlDatabase& database, QString* error);
    QList<MemoryLibraryRecord> libraries(QString* error = nullptr) const;
    std::optional<MemoryLibraryRecord> library(const QString& id, QString* error = nullptr) const;
    std::optional<MemoryLibraryRecord> forFolder(qint64 rootId) const;
    std::optional<MemoryLibraryRecord> ensureCodexLibrary(QString* error = nullptr);
    std::optional<MemoryLibraryRecord> registerFolder(qint64 id, QString* error = nullptr);
    bool setEnabled(const QString& id, bool enabled, QString* error = nullptr);
    bool setGuide(const QString& id, qint64 noteId, QString* error = nullptr);
    bool setImagesEnabled(const QString& id, bool enabled, QString* error = nullptr);
    QList<NoteSummary> notes(const QString& id, const QString& query = {}, QString* error = nullptr) const;
    bool contains(const QString& id, qint64 noteId) const;
    bool containsFolder(const QString& id, qint64 folderId) const;
    static QString sectionName(MemorySection section);
    static QList<MemorySectionInfo> sections();
    bool ensureSections(const QString& id, QString* error = nullptr);
    std::optional<MemorySection> registrationSection(const QString& id, qint64 folderId) const;
    bool registrationAllowed(const QString& id, qint64 folderId) const;
    QList<MemoryGroup> groups(const QString& id, QString* error = nullptr) const;
    std::optional<MemoryGroup> createGroup(const QString& id, const QString& name,
        qint64 parentId, QString* error = nullptr);
    std::optional<MemoryFolderImport> importFolder(const QString& id, const QString& source,
        qint64 parentId, const QString& name, StorageMode storage, QString* error = nullptr);
    QList<MemoryProject> projects(const QString& id, QString* error = nullptr) const;
    bool saveProject(const QString& id, const MemoryProject& value, QString* error = nullptr);
    QString projectFingerprint(qint64 folderId) const;
    QString overview(const QString& id, QString* error = nullptr) const;
    QJsonObject proposal(const QString& id) const;
    QJsonArray proposals(const QString& libraryId) const;
    QString queueProposal(const QString& libraryId, const QJsonObject& value, QString* error = nullptr);
    bool finishProposal(const QString& proposalId, const QString& status, QString* error = nullptr);

private:
    QSqlDatabase connection() const;
    Database& m_database;
};

namespace MemoryLibraryMcp
{
QJsonArray tools();
QJsonObject callTool(
    Database& database, const QString& libraryId, const QString& name, const QJsonObject& arguments);
QJsonObject currentEntry(
    Database& database, const QString& libraryId, qint64 noteId, QString* markdown, QString* error);
bool validateProposal(Database& database, const QJsonObject& proposal, QString* error);
}

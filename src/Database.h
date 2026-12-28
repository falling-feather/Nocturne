#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

#include <optional>
#include "ItemMetadata.h"

struct NoteSummary {
    qint64 id = 0;
    qint64 folderId = 0;
    QString title;
    QString excerpt;
    QString kind = QStringLiteral("note");
    int bodyRevision = 1;
    QByteArray contentHash;
    QDateTime createdAt;
    QDateTime updatedAt;
    ItemMetadata metadata;
};

struct NoteRecord : NoteSummary {
    QString html;
    QString plainText;
};

struct FolderRecord {
    qint64 id = 0;
    qint64 parentId = 0;
    QString name;
    int sortOrder = 0;
    ItemMetadata metadata;
};

struct TodoRecord {
    qint64 id = 0;
    QString text;
    bool done = false;
    QDateTime dueAt;
    int sortOrder = 0;
    qint64 noteId = 0;
    QString anchor;
    QString noteTitle;
    qint64 noteFolderId = 0;
};

struct NoteSourceRecord {
    qint64 noteId = 0;
    qint64 sourceNoteId = 0;
    QString sourceKind;
    QDateTime sourceUpdatedAt;
    int position = 0;
};

struct LinkedSourceRecord {
    qint64 noteId = 0;
    QString sourcePath;
    QString sourceKind;
    QByteArray sourceHash;
    QDateTime linkedAt;
};
enum class DocumentChangeKind { Added, Updated, FolderAdded, Missing };
struct LinkedNoteChange {
    DocumentChangeKind kind = DocumentChangeKind::Added;
    qint64 beforeVersion = 0, afterVersion = 0;
};

class Database {
public:
    static QByteArray contentHash(const QString& html);
    static QString noteExcerpt(const QString& plainText);
    static constexpr qint64 AllFolders = -1;
    static constexpr qint64 UnfiledFolder = 0;

    Database();
    ~Database();

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    bool open(QString *error = nullptr);
    QString dataDirectory() const;
    qint64 dataVersion() const;
    bool hasActiveNotes(QString* error = nullptr) const;
    static bool compactStorage(const QString& directory, QString* error);

    QList<NoteSummary> listNoteSummaries(const QString &filter = QString(),
                                         QString *error = nullptr,
                                         qint64 folderFilter = AllFolders) const;
    std::optional<NoteRecord> note(qint64 id, QString *error = nullptr) const;
    qint64 createNote(const QString &title,
                      const QString &html,
                      const QString &plainText,
                      QString *error = nullptr,
                      qint64 folderId = UnfiledFolder,
                      const QString &kind = QStringLiteral("note"));
    bool updateNote(qint64 id,
                    const QString &title,
                    const QString &html,
                    const QString &plainText,
                    QString *error = nullptr,
                    const QString& reason = QStringLiteral("编辑保存"),
                    const QByteArray& expectedHash = {},
                    const QByteArray* sourceBytes = nullptr,
                    const QString& newSourcePath = {}, const QString& newSourceKind = {});
    bool renameNote(qint64 id,
                    const QString &title,
                    QString *error = nullptr);
    bool moveNoteToFolder(qint64 id,
                          qint64 folderId,
                          QString *error = nullptr);
    bool softDeleteNote(qint64 id, QString *error = nullptr);
    qint64 collectStickyNotes(const QList<qint64> &stickyIds,
                              const QString &title,
                              qint64 folderId = UnfiledFolder,
                              QString *error = nullptr);
    QList<NoteSourceRecord> noteSources(qint64 noteId,
                                        QString *error = nullptr) const;

    QList<FolderRecord> listFolders(QString *error = nullptr) const;
    qint64 createFolder(const QString &name,
                        QString *error = nullptr,
                        qint64 parentId = 0);
    bool renameFolder(qint64 id,
                      const QString &name,
                      QString *error = nullptr);
    bool deleteFolder(qint64 id, QString *error = nullptr);
    bool moveFolder(qint64 id, qint64 parentId, QString* error = nullptr);
    bool moveFolders(const QList<qint64>& ids, qint64 parentId, QString* error = nullptr);
    qint64 importNote(const QString& sourcePath, const QByteArray& sourceHash,
        const QString& title, const QString& html, const QString& plainText,
        qint64 folderId, bool* skipped, QString* error = nullptr);
    qint64 linkNote(const QString& sourcePath, const QByteArray& sourceHash,
        const QString& sourceKind, const QString& title, const QString& html,
        const QString& plainText, qint64 folderId, bool* skipped,
        QString* error = nullptr, const QByteArray* sourceBytes = nullptr,
        const QString& libraryScope = {}, LinkedNoteChange* change = nullptr);
    QString noteSourcePath(qint64 noteId) const;
    qint64 ensureImportedFolder(const QString& sourcePath, const QString& name,
        qint64 parentId, QString* error = nullptr);
    qint64 ensureLinkedFolder(const QString& sourcePath, const QString& name,
        qint64 parentId, QString* error = nullptr, const QString& libraryScope = {});
    std::optional<LinkedSourceRecord> linkedSource(qint64 noteId,
        QString* error = nullptr) const;
    QList<LinkedSourceRecord> linkedSourcesUnder(const QString& directory, QString* error = nullptr) const;
    bool relinkReadOnlyFile(const LinkedSourceRecord& source,const QByteArray& expectedContentHash,
        const QString& html,const QString& plainText,QString* error=nullptr);
    bool updateLinkedSourceHash(qint64 noteId, const QByteArray& sourceHash,
        QString* error = nullptr);

    std::optional<NoteRecord> stickyNote(QString *error = nullptr) const;
    qint64 saveStickyNote(const QString &text, QString *error = nullptr);
    qint64 saveStickyNote(qint64 id,
                          const QString &text,
                          QString *error = nullptr);

    QList<TodoRecord> listTodos(QString *error = nullptr) const;
    qint64 createTodo(const QString &text, QString *error = nullptr);
    qint64 createLinkedTodo(qint64 noteId, int expectedRevision, const QString& text,
        const QString& anchor, const QString& html, const QString& plainText,
        QString* error = nullptr);
    bool updateTodoDone(qint64 id, bool done, QString *error = nullptr);
    bool deleteCompletedTodos(QString *error = nullptr);
    bool deleteTodo(qint64 id, QString* error = nullptr);

    // Compatibility wrappers for the 0.1.0 quick-note API.
    QString quickNote(QString *error = nullptr) const;
    bool saveQuickNote(const QString &text, QString *error = nullptr);

private:
    friend class MetadataStore;
    friend class WorkspaceStore;
    friend class MemoryLibraryStore;
    friend class StyleLibraryStore;
    friend class ManagedStorage;
    QString connectionName_;
    QString dataDirectory_;
    bool ftsEnabled_ = false;
};

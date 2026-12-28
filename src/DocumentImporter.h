#pragma once
#include <QThread>
#include <QByteArray>
#include <QStringList>
#include <QHash>
#include "ManagedStorage.h"

class Database;
struct DocumentChange {
    DocumentChangeKind kind = DocumentChangeKind::Added;
    QString sourcePath, displayPath;
    qint64 noteId = 0, beforeVersion = 0, afterVersion = 0;
};

class DocumentImporter final : public QThread {
    Q_OBJECT
public:
    DocumentImporter(QStringList paths, qint64 parentFolder, QObject* parent = nullptr,
        bool linkSources = false, QString rootNameOverride = QString());
    void runNow() { run(); }
    void runWithDatabase(Database& database);
    static bool readDocument(const QString& sourcePath, QString* html,
        QString* plainText, QByteArray* sourceBytes = nullptr,
        QString* error = nullptr);
    static void renderDocument(const QString& text, const QString& kind, const QString& directory,
        QString* html, QString* plainText);
    void setRootParents(const QHash<QString,qint64>& parents) { m_rootParents = parents; }
    void setRefreshMode() { m_registerScanRoots = false; m_collectChanges = true; }
    void setRootLabels(const QHash<QString,QString>& labels) { m_rootLabels=labels; }
    void setStorageMode(StorageMode mode) { m_linkSources = true; m_managed = mode == StorageMode::Managed; }
    void setLibraryScope(const QString& id) { m_libraryScope = id; }
    static QStringList localResources(const QString& file, QString* error);
    static bool linkRecentProjectDocs(const QString& workspaceRoot, int days,
        QString* report = nullptr);
    int imported = 0;
    int skipped = 0;
    qint64 lastNoteId = 0;
    QStringList errors;
    QList<DocumentChange> changes;
signals:
    void progress(int imported, int skipped, const QString& currentFile);
protected:
    void run() override;
private:
    QStringList m_paths;
    qint64 m_parentFolder;
    bool m_linkSources = false;
    bool m_managed = false;
    bool m_registerScanRoots = true;
    bool m_collectChanges = false;
    QString m_rootNameOverride;
    QString m_libraryScope;
    QHash<QString,qint64> m_rootParents;
    QHash<QString,QString> m_rootLabels;
};

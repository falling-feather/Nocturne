#pragma once
#include "Database.h"
#include <QSqlDatabase>
#include <QStringList>

enum class StorageMode { Linked, Managed };
enum class ContentKind { Websites, Documents };

struct StoredContent {
    QString id, source, path;
    ContentKind kind = ContentKind::Documents;
    bool created = false;
};

struct ContentCopyOptions {
    int maxFiles = 8192;
    qint64 maxBytes = 256 * 1024 * 1024;
    bool skipGenerated = true;
};

// Copies are owned by the data directory. Originals are never changed or removed.
class ManagedStorage {
public:
    explicit ManagedStorage(Database& database) : m_database(database) {}
    static bool initialize(QSqlDatabase& database, QString* error);
    std::optional<StoredContent> preserve(const QString& source, ContentKind kind,
        const QStringList& resources = {}, QString* error = nullptr);
    std::optional<StoredContent> fromSource(const QString& source, ContentKind kind) const;
    std::optional<StoredContent> containing(const QString& path) const;
    QString rootDirectory() const;
    bool ensureDirectories(QString* error = nullptr) const;
    static bool copyTree(const QString& source, const QString& destination,
        const ContentCopyOptions& options, int* files, qint64* bytes, QString* error);
    static bool isGeneratedDirectory(const QString& name);
    static bool hasPathLink(const QString& path);

private:
    QSqlDatabase connection() const;
    Database& m_database;
};

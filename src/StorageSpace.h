#pragma once

#include <QString>
#include <functional>

// Logical bytes describe the content. Disk bytes reflect transparent NTFS
// compression where available, without counting cluster rounding or metadata.
namespace StorageSpace {
struct Usage {
    qint64 logical = 0;
    qint64 disk = 0;
    qint64 eligible = 0;
    int files = 0;

    Usage& operator+=(const Usage& other);
};

struct Report {
    Usage database;
    Usage attachments;
    Usage library;
    Usage backups;
    Usage other;
    int automatic = 0;
    int manual = 0;
    int skipped = 0;
    bool canCompress = false;
    qint64 activeNotes = -1;
    qint64 deletedNotes = 0;
    qint64 historyBytes = 0;
    qint64 freePagesBytes = 0;
    QString databaseError;
    Usage total() const;
};

struct Compression {
    qint64 saved = 0;
    int changed = 0;
    int skipped = 0;
    bool cancelled = false;
};

Report inspect(const QString& directory);
enum class Scope { Backups, BackupsAndImages };
using Progress = std::function<void(qint64)>;
Compression compressFiles(const QString& directory, Scope scope, Progress progress = {});
// Only called on the private, unpublished staging tree of a new backup.
Compression compressNewSnapshot(const QString& staging);
} // namespace StorageSpace

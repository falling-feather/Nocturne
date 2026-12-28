#include "StorageSpace.h"

#include "BackupManager.h"
#include "ManagedStorage.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QUuid>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

namespace StorageSpace {
namespace {
// Below a single NTFS compression unit the potential savings are negligible.
constexpr qint64 minimumBytes = 64 * 1024;

bool supportsCompression(const QString& path)
{
#ifdef Q_OS_WIN
    wchar_t volume[MAX_PATH];
    DWORD flags = 0;
    return GetVolumePathNameW(QDir::toNativeSeparators(path).toStdWString().c_str(), volume, MAX_PATH)
        && GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0)
        && (flags & FILE_FILE_COMPRESSION);
#else
    Q_UNUSED(path)
    return false;
#endif
}

bool interrupted()
{
    return QThread::currentThread()->isInterruptionRequested();
}

void describeDatabase(const QString& directory, Report& report)
{
    const auto path = QDir(directory).filePath("notebook.sqlite3");
    if (!QFileInfo(path).isFile() || ManagedStorage::hasPathLink(path)) return;
    const auto connection = "usage-" + QUuid::createUuid().toString(QUuid::Id128);
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if (db.open()) {
            // Only read row counts, compressed BLOB lengths and page headers.
            // The reusable pages and history are already part of the DB size.
            QSqlQuery info(db);
            if (info.exec("SELECT (SELECT COUNT(*) FROM notes WHERE deleted_at IS NULL),"
                          "(SELECT COUNT(*) FROM notes WHERE deleted_at IS NOT NULL),"
                          "(SELECT COALESCE(SUM(length(payload)),0) FROM note_versions),"
                          "(SELECT page_size FROM pragma_page_size) * (SELECT freelist_count FROM pragma_freelist_count)")
                && info.next()) {
                report.activeNotes = info.value(0).toLongLong();
                report.deletedNotes = info.value(1).toLongLong();
                report.historyBytes = info.value(2).toLongLong();
                report.freePagesBytes = info.value(3).toLongLong();
            } else {
                report.databaseError = info.lastError().text();
            }
        } else {
            report.databaseError = db.lastError().text();
        }
    }
    QSqlDatabase::removeDatabase(connection);
}

#ifdef Q_OS_WIN
qint64 compressedSize(const std::wstring& path, qint64 fallback)
{
    DWORD high = 0;
    SetLastError(ERROR_SUCCESS);
    DWORD low = GetCompressedFileSizeW(path.c_str(), &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != ERROR_SUCCESS)
        return fallback;
    return qMin(fallback, qint64((quint64(high) << 32) | low));
}

// Never link backup files together. A write to an independently restored
// attachment must not affect another snapshot or the working library.
bool compressFile(const std::wstring& path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    BY_HANDLE_FILE_INFORMATION info{};
    USHORT mode = COMPRESSION_FORMAT_DEFAULT;
    DWORD returned = 0;
    const DWORD unsafe = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY
        | FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED;
    const bool success = GetFileInformationByHandle(file, &info)
        && info.nNumberOfLinks == 1 && !(info.dwFileAttributes & unsafe)
        && DeviceIoControl(file, FSCTL_SET_COMPRESSION, &mode, sizeof(mode),
                           nullptr, 0, &returned, nullptr);
    CloseHandle(file);
    return success;
}
#endif

class Visitor {
public:
    explicit Visitor(Compression* result = nullptr, Progress progress = {})
        : compression(result), advanced(std::move(progress)) {}

    int skipped = 0;

    Usage visit(const QFileInfo& info, bool eligible)
    {
        if (interrupted()) return {};
        if (info.isSymLink() || info.isJunction()) {
            ++skipped;
            return {};
        }
#ifdef Q_OS_WIN
        const auto path = QDir::toNativeSeparators(info.absoluteFilePath()).toStdWString();
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            ++skipped;
            return {};
        }
#endif
        if (info.isDir()) {
            if (!info.isReadable()) {
                ++skipped;
                return {};
            }
            Usage contents;
            const auto entries = QDir(info.absoluteFilePath()).entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
            for (const auto& entry : entries) {
                if (interrupted()) break;
                contents += visit(entry, eligible);
            }
            return contents;
        }
        if (!info.isFile()) return {};
        Usage size{info.size(), info.size(), 0, 1};
#ifdef Q_OS_WIN
        if (attributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE)) {
            size.disk = compressedSize(path, size.logical);
        } else if (eligible && size.logical >= minimumBytes
                   && !(attributes & (FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_READONLY))) {
            size.eligible = size.logical;
            if (compression) {
                if (compressFile(path)) {
                    ++compression->changed;
                    size.disk = compressedSize(path, size.logical);
                    compression->saved += size.logical - size.disk;
                } else {
                    ++skipped;
                }
                if (advanced) advanced(size.logical);
            }
        }
#endif
        return size;
    }

    Usage attachments(const QFileInfo& folder)
    {
        if (!folder.isDir() || folder.isSymLink() || folder.isJunction()) {
            ++skipped;
            return {};
        }
        Usage usage;
        // Only local PNGs written to the attachment root are eligible.
        // Imported documents, linked originals and web projects stay untouched.
        const auto entries = QDir(folder.absoluteFilePath()).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
        for (const auto& item : entries) {
            if (interrupted()) break;
            const bool image = item.isFile() && item.suffix().compare("png", Qt::CaseInsensitive) == 0;
            if (image || !compression) usage += visit(item, image);
        }
        return usage;
    }

    Usage snapshot(const QString& directory)
    {
        Usage usage;
        const auto entries = QDir(directory).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
        for (const auto& item : entries) {
            const bool eligible = (item.fileName() == "notebook.sqlite3" && item.isFile())
                || ((item.fileName() == "attachments" || item.fileName() == "library") && item.isDir());
            if (eligible || !compression)
                usage += visit(item, eligible);
        }
        return usage;
    }

private:
    Compression* compression;
    Progress advanced;
};

void walkBackups(const QString& root, Visitor& visitor, Report* report)
{
    const auto entries = QDir(root).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
    for (const auto& entry : entries) {
        if (interrupted()) break;
        const auto kind = BackupManager::snapshotKind(entry);
        if (!kind) {
            if (report) report->backups += visitor.visit(entry, false);
            continue;
        }
        const auto usage = visitor.snapshot(entry.absoluteFilePath());
        if (report) {
            report->backups += usage;
            if (*kind == BackupKind::Automatic) ++report->automatic;
            else ++report->manual;
        }
    }
}
} // namespace

Usage& Usage::operator+=(const Usage& other)
{
    logical += other.logical;
    disk += other.disk;
    eligible += other.eligible;
    files += other.files;
    return *this;
}

Usage Report::total() const
{
    Usage usage;
    usage += database;
    usage += attachments;
    usage += library;
    usage += backups;
    usage += other;
    return usage;
}

Report inspect(const QString& directory)
{
    Report report;
    if (!QFileInfo(directory).isDir() || ManagedStorage::hasPathLink(directory)) {
        ++report.skipped;
        return report;
    }
    report.canCompress = supportsCompression(directory);
    describeDatabase(directory, report);
    Visitor visitor;
    auto entries = QDir(directory).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
    for (const auto& item : entries) {
        if (interrupted()) break;
        const auto name = item.fileName();
        if (name == "backups" && item.isDir() && !item.isSymLink() && !item.isJunction())
            walkBackups(item.absoluteFilePath(), visitor, &report);
        else if (name == "notebook.sqlite3" || name == "notebook.sqlite3-wal" || name == "notebook.sqlite3-shm")
            report.database += visitor.visit(item, false);
        else if (name == "attachments")
            report.attachments += visitor.attachments(item);
        else if (name == "library" || name == "styles")
            report.library += visitor.visit(item, false);
        else
            report.other += visitor.visit(item, false);
    }
    report.skipped += visitor.skipped;
    return report;
}

Compression compressFiles(const QString& directory, Scope scope, Progress progress)
{
    Compression result;
    const QString root = QDir(directory).filePath("backups");
    if (!QFileInfo(directory).isDir() || ManagedStorage::hasPathLink(directory) || !supportsCompression(directory)) {
        ++result.skipped;
        return result;
    }
    Visitor visitor(&result, std::move(progress));
    if (QFileInfo::exists(root)) {
        if (ManagedStorage::hasPathLink(root) || !QFileInfo(root).isDir())
            ++visitor.skipped;
        else
            walkBackups(root, visitor, nullptr);
    }
    const QFileInfo images(QDir(directory).filePath("attachments"));
    if (!interrupted() && scope == Scope::BackupsAndImages && images.exists())
        visitor.attachments(images);
    result.skipped = visitor.skipped;
    result.cancelled = interrupted();
    return result;
}

Compression compressNewSnapshot(const QString& staging)
{
    Compression result;
    if (supportsCompression(staging)) {
        Visitor visitor(&result);
        visitor.snapshot(staging);
        result.skipped = visitor.skipped;
    }
    return result;
}
} // namespace StorageSpace

#pragma once
#include <QJsonObject>
#include <QSettings>
#include <QString>
#include <QUrl>
#include <memory>

// One locator for the desktop and every MCP process; no bulk data lives here.
class DataLocation {
public:
    static std::unique_ptr<QSettings> settings();
    static QString legacy();
    static QString configured();
    static QString current(QString* error = nullptr);
    static QString suggested();
    static bool configure(const QString& directory, QString* error = nullptr, const QString& previous = {});
    static QString remapPath(const QString& path, const QString& from, const QString& to);
    static QUrl remapUrl(const QUrl& url, const QString& from, const QString& to);
    static QString mapPath(const QString& path);
    static QString rewriteHtml(const QString& html, const QString& from, const QString& to);
    static QJsonObject migration();
    static bool setMigration(const QJsonObject& state, QString* error = nullptr);
    static bool migrationPending();
    static bool processAlive(qint64 pid, const QString& identity = {});
    static QString processToken(qint64 pid);
    static QString registerClient(const QString& directory);
    static void unregisterClient(const QString& client);
    static void acknowledge(const QString& client, const QString& job);
    static bool clientsPaused(const QString& directory, const QString& job);
};

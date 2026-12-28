#pragma once
#include <QString>

class DataMigration {
public:
    static bool validateTarget(const QString& source, const QString& target, QString* error = nullptr);
    static QString prepare(const QString& source, const QString& target, qint64 ownerPid, QString* error = nullptr);
    static bool execute(const QString& job, QString* error = nullptr);
    static bool repairReferences(const QString& directory, QString* error = nullptr);
    static int runHelper(int argc, char** argv);
};

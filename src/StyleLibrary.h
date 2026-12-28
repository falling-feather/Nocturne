#pragma once
#include "Database.h"
#include "ManagedStorage.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSqlDatabase>

enum class FrontendStage { Reference, InProgress, Ready };
QString frontendStageKey(FrontendStage stage);
QString frontendStageName(FrontendStage stage);
std::optional<FrontendStage> frontendStage(const QString &key);

struct StyleProject {
  QString id, libraryId, name, root, entry, description, verifiedHash,
      updatedAt;
  FrontendStage stage = FrontendStage::Reference;
  bool stale = false;
  StorageMode storage = StorageMode::Linked;
  QString originalRoot;
};
struct StyleAsset {
  QString id, projectId, name, path, kind, description;
};
struct StyleProjectInput {
  QString name, root, entry, description;
  FrontendStage stage = FrontendStage::Reference;
  StorageMode storage = StorageMode::Linked;
};
class StyleLibraryStore {
public:
  explicit StyleLibraryStore(Database &db) : m_database(db) {}
  static bool initialize(QSqlDatabase &db, QString *error);
  QString ensureLibrary(QString *error = nullptr);
  bool enabled(const QString &library) const;
  bool setEnabled(const QString &library, bool value, QString *error = nullptr);
  qint64 dataVersion(QString *error = nullptr) const;
  QList<StyleProject> projects(const QString &library,
                               const QString &query = {},
                               QString *error = nullptr) const;
  std::optional<StyleProject> project(const QString &library, const QString &id,
                                      QString *error = nullptr) const;
  QString addProject(const QString &library, const StyleProjectInput &input,
                     QString *error = nullptr, bool *created = nullptr);
  bool updateProject(const StyleProject &value, QString *error = nullptr);
  bool preserveProject(const QString &library, const QString &id, QString *error = nullptr);
  bool removeProject(const QString &library, const QString &id,
                     QString *error = nullptr);
  QList<StyleAsset> assets(const QString &library, const QString &project,
                           QString *error = nullptr) const;
  QString addAsset(const QString &library, const QString &project,
                   const QString &path, const QString &name,
                   const QString &kind, const QString &description = {},
                   QString *error = nullptr, bool *created = nullptr);
  bool removeAsset(const QString &library, const QString &asset,
                   QString *error = nullptr);
  QString previewPath(const QString &library, const QString &project) const;
  static QString resolve(const QString &root, const QString &relative,
                         QString *error = nullptr);
  static QString fingerprint(const QString &root, const QString &entry);
  QString ensureExample(const QString &library, const QString &root,
                        QString *error = nullptr, bool *created = nullptr);

private:
  QSqlDatabase connection() const;
  Database &m_database;
};
namespace StyleLibraryMcp {
QJsonArray tools();
QJsonObject callTool(Database &db, const QString &library, const QString &name,
                     const QJsonObject &arguments);
} // namespace StyleLibraryMcp

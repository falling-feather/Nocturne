#include "StyleLibrary.h"
#include "StyleFiles.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>

namespace {
bool run(QSqlQuery &query, QString *error) {
  if (query.exec())
    return true;
  if (error)
    *error = query.lastError().text();
  return false;
}
QString now() {
  return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
QString uuid() { return QUuid::createUuid().toString(QUuid::Id128); }
void fail(QString *error, const QString &message) {
  if (error)
    *error = message;
}
bool inside(const QString &path, const QString &root) {
  return !path.isEmpty() && path.startsWith(root + "/", Qt::CaseInsensitive);
}
StyleProject record(QSqlQuery &q) {
  StyleProject p;
  p.id = q.value(0).toString();
  p.libraryId = q.value(1).toString();
  p.name = q.value(2).toString();
  p.root = q.value(3).toString();
  p.entry = q.value(4).toString();
  p.description = q.value(5).toString();
  p.stage =
      frontendStage(q.value(6).toString()).value_or(FrontendStage::Reference);
  p.verifiedHash = q.value(7).toString();
  p.updatedAt = q.value(8).toString();
  if (p.stage == FrontendStage::Ready) {
    const auto hash = StyleLibraryStore::fingerprint(p.root, p.entry);
    p.stale = hash.isEmpty() || hash != p.verifiedHash;
  }
  return p;
}
const char *columns = "id,library_id,name,root_path,entry_path,description,"
                      "stage,verified_hash,updated_at";
std::optional<QString> stageFingerprint(const QString &root, const QString &entry,
                                       FrontendStage stage, QString *error) {
  if (stage != FrontendStage::Ready)
    return QString("");
  const auto hash = StyleLibraryStore::fingerprint(root, entry);
  if (!hash.isEmpty())
    return hash;
  fail(error, QStringLiteral("无法确认此项目。请检查 HTML 入口与文件，支持至多 "
                            "2048 个文件、64 MiB 的静态目录。"));
  return std::nullopt;
}
} // namespace
QString frontendStageKey(FrontendStage stage) {
  switch (stage) {
  case FrontendStage::Reference:
    return "reference";
  case FrontendStage::InProgress:
    return "in_progress";
  case FrontendStage::Ready:
    return "ready";
  }
  return {};
}
QString frontendStageName(FrontendStage stage) {
  switch (stage) {
  case FrontendStage::Reference:
    return QStringLiteral("参考资料");
  case FrontendStage::InProgress:
    return QStringLiteral("制作中");
  case FrontendStage::Ready:
    return QStringLiteral("已完善前端");
  }
  return {};
}
std::optional<FrontendStage> frontendStage(const QString &key) {
  if (key == "reference")
    return FrontendStage::Reference;
  if (key == "in_progress")
    return FrontendStage::InProgress;
  if (key == "ready")
    return FrontendStage::Ready;
  return std::nullopt;
}
QSqlDatabase StyleLibraryStore::connection() const {
  return QSqlDatabase::database(m_database.connectionName_, false);
}
bool StyleLibraryStore::initialize(QSqlDatabase &db, QString *error) {
  for (const auto &sql : QStringList{
           "CREATE TABLE IF NOT EXISTS style_libraries(id TEXT PRIMARY "
           "KEY,name TEXT NOT NULL,enabled INTEGER NOT NULL DEFAULT 0 "
           "CHECK(enabled IN(0,1)))",
           "CREATE TABLE IF NOT EXISTS style_projects(id TEXT PRIMARY "
           "KEY,library_id TEXT NOT NULL REFERENCES style_libraries(id) ON "
           "DELETE CASCADE,name TEXT NOT NULL,root_path TEXT COLLATE NOCASE "
           "NOT NULL,entry_path TEXT NOT NULL,description TEXT NOT NULL "
           "DEFAULT '',stage TEXT NOT NULL DEFAULT 'reference' CHECK(stage "
           "IN('reference','in_progress','ready')),verified_hash TEXT NOT NULL "
           "DEFAULT '',updated_at TEXT NOT "
           "NULL,UNIQUE(library_id,root_path,entry_path))",
           "CREATE TABLE IF NOT EXISTS style_assets(id TEXT PRIMARY "
           "KEY,project_id TEXT NOT NULL REFERENCES style_projects(id) ON "
           "DELETE CASCADE,name TEXT NOT NULL,relative_path TEXT NOT NULL,kind "
           "TEXT NOT NULL CHECK(kind "
           "IN('reference','image','source')),description TEXT NOT NULL "
           "DEFAULT '',UNIQUE(project_id,relative_path))"}) {
    QSqlQuery q(db);
    if (!q.exec(sql)) {
      fail(error, q.lastError().text());
      return false;
    }
  }
  return true;
}
QString StyleLibraryStore::ensureLibrary(QString *error) {
  QSqlQuery q(connection());
  if (!q.exec("SELECT id FROM style_libraries ORDER BY rowid LIMIT 1")) {
    fail(error, q.lastError().text());
    return {};
  }
  if (q.next())
    return q.value(0).toString();
  const auto id = uuid();
  q.prepare("INSERT INTO style_libraries(id,name) VALUES(?,?)");
  q.addBindValue(id);
  q.addBindValue(QStringLiteral("前端风格库"));
  return run(q, error) ? id : QString();
}
bool StyleLibraryStore::enabled(const QString &id) const {
  QSqlQuery q(connection());
  q.prepare("SELECT enabled FROM style_libraries WHERE id=?");
  q.addBindValue(id);
  return q.exec() && q.next() && q.value(0).toBool();
}
bool StyleLibraryStore::setEnabled(const QString &id, bool enabled,
                                   QString *error) {
  QSqlQuery q(connection());
  q.prepare("UPDATE style_libraries SET enabled=? WHERE id=?");
  q.addBindValue(enabled ? 1 : 0);
  q.addBindValue(id);
  return run(q, error) && q.numRowsAffected() == 1;
}
qint64 StyleLibraryStore::dataVersion(QString *error) const {
  QSqlQuery query(connection());
  query.prepare("PRAGMA data_version");
  return run(query, error) && query.next() ? query.value(0).toLongLong() : -1;
}
QList<StyleProject> StyleLibraryStore::projects(const QString &id,
                                                const QString &query,
                                                QString *error) const {
  QSqlQuery q(connection());
  q.prepare(QString("SELECT %1 FROM style_projects WHERE library_id=? ORDER BY "
                    "updated_at DESC,name")
                .arg(columns));
  q.addBindValue(id);
  QList<StyleProject> values;
  if (!run(q, error))
    return values;
  while (q.next()) {
    auto p = record(q);
    if (const auto content = ManagedStorage(m_database).containing(p.root)) {
      p.storage = StorageMode::Managed;
      p.originalRoot = content->source;
    }
    if (query.isEmpty() ||
        (p.name + " " + p.description).contains(query, Qt::CaseInsensitive))
      values.append(p);
  }
  return values;
}
std::optional<StyleProject> StyleLibraryStore::project(const QString &library,
                                                       const QString &id,
                                                       QString *error) const {
  QSqlQuery q(connection());
  q.prepare(QString("SELECT %1 FROM style_projects WHERE library_id=? AND id=?")
                .arg(columns));
  q.addBindValue(library);
  q.addBindValue(id);
  if (!run(q, error) || !q.next())
    return std::nullopt;
  auto p = record(q);
  if (const auto content = ManagedStorage(m_database).containing(p.root)) {
    p.storage = StorageMode::Managed;
    p.originalRoot = content->source;
  }
  return p;
}
QString StyleLibraryStore::resolve(const QString &root, const QString &relative,
                                   QString *error) {
  return StyleFiles::resolve(root, relative, error);
}
QString StyleLibraryStore::fingerprint(const QString &root,
                                       const QString &entry) {
  if (resolve(root, entry).isEmpty())
    return {};
  QCryptographicHash digest(QCryptographicHash::Sha256);
  QStringList pending{root};
  int files = 0;
  qint64 bytes = 0;
  const QSet<QString> excluded = {
      ".git", "node_modules", ".cache", ".venv", "__pycache__", ".vs", ".idea"};
  int directories = 0;
  while (!pending.isEmpty()) {
    if (++directories > 2048)
      return {};
    const auto directory = pending.takeFirst();
    for (const auto &file : QDir(directory).entryInfoList(
             QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
      if (file.isSymLink() || file.isJunction())
        continue;
      if (file.isDir()) {
        if (!excluded.contains(file.fileName()))
          pending.append(file.absoluteFilePath());
        continue;
      }
      const QString relative =
          QDir(root).relativeFilePath(file.absoluteFilePath());
      if (resolve(root, relative).isEmpty())
        return {};
      if (++files > 2048 || (bytes += file.size()) > 64 * 1024 * 1024)
        return {};
      QFile source(file.absoluteFilePath());
      if (!source.open(QIODevice::ReadOnly))
        return {};
      digest.addData(relative.toUtf8());
      digest.addData("\0", 1);
      digest.addData(QByteArray::number(file.size()));
      digest.addData("\0", 1);
      if (!digest.addData(&source))
        return {};
    }
  }
  return QString::fromLatin1(digest.result().toHex());
}
QString StyleLibraryStore::addProject(const QString &library, const StyleProjectInput &input,
                                      QString *error, bool *created) {
  if (created)
    *created = false;
  if (error)
    error->clear();
  if (ManagedStorage::hasPathLink(input.root)) {
    fail(error, QStringLiteral("项目目录不能使用符号链接或目录联接。")); return {};
  }
  ManagedStorage storage(m_database);
  const auto stored = storage.fromSource(input.root, ContentKind::Websites);
  const auto canonical = QFileInfo(stored ? stored->path : input.root).canonicalFilePath();
  if (input.name.trimmed().isEmpty() || input.name.size() > 160 || input.description.size() > 8000
      || !frontendStage(frontendStageKey(input.stage))) {
    fail(error, QStringLiteral("项目名称、说明或阶段无效。"));
    return {};
  }
  if (!QDir::isAbsolutePath(input.root) || !QFileInfo(canonical).isDir() || QDir(canonical).isRoot()) {
    fail(error, QStringLiteral("请选择实际存在的项目目录绝对路径，不能使用盘符根目录。"));
    return {};
  }
  const auto data = QFileInfo(m_database.dataDirectory()).canonicalFilePath();
  const auto owned = storage.containing(canonical);
  if ((canonical.compare(data, Qt::CaseInsensitive) == 0 ||
      inside(data, canonical) || inside(canonical, data))
      && (!owned || owned->kind != ContentKind::Websites || owned->path != canonical)) {
    fail(error,
         QStringLiteral("不能将夜航资料目录或其上级目录作为网页项目根目录。"));
    return {};
  }
  QString entry("");
  if (!input.entry.isEmpty()) {
    const auto file = resolve(canonical, input.entry, error);
    if (file.isEmpty()) return {};
    if (!QStringList{"html", "htm"}.contains(QFileInfo(file).suffix().toLower())) {
      fail(error, QStringLiteral("网页入口必须是项目内的 HTML 或 HTM 文件。"));
      return {};
    }
    entry = QDir(canonical).relativeFilePath(file);
  }
  QSqlQuery q(connection());
  q.prepare("SELECT id FROM style_projects WHERE library_id=? AND root_path=? "
            "AND entry_path=? COLLATE NOCASE");
  q.addBindValue(library);
  q.addBindValue(canonical);
  q.addBindValue(entry);
  if (!run(q, error))
    return {};
  if (q.next()) {
    const auto id = q.value(0).toString();
    return input.storage == StorageMode::Managed && !preserveProject(library, id, error) ? QString() : id;
  }
  const auto hash = stageFingerprint(canonical, entry, input.stage, error);
  if (!hash) return {};
  q.prepare("SELECT 1 FROM style_libraries WHERE id=?");
  q.addBindValue(library);
  if (!run(q, error) || !q.next()) { fail(error, QStringLiteral("资料库不存在。")); return {}; }
  QString root = canonical;
  if (input.storage == StorageMode::Managed) {
    const auto saved = storage.preserve(canonical, ContentKind::Websites, {}, error);
    if (!saved) return {};
    root = saved->path;
  }
  const auto id = uuid();
  q.prepare("INSERT INTO "
            "style_projects(id,library_id,name,root_path,entry_path,description,stage,verified_hash,updated_at)"
            " VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(library_id,root_path,entry_path) DO NOTHING");
  q.addBindValue(id);
  q.addBindValue(library);
  q.addBindValue(input.name.trimmed());
  q.addBindValue(root);
  q.addBindValue(entry);
  q.addBindValue(input.description.isNull() ? QString("") : input.description);
  q.addBindValue(frontendStageKey(input.stage));
  q.addBindValue(*hash);
  q.addBindValue(now());
  if (!run(q, error)) return {};
  if (q.numRowsAffected() == 1) {
    if (created) *created = true;
    return id;
  }
  q.prepare("SELECT id FROM style_projects WHERE library_id=? AND root_path=? AND entry_path=? COLLATE NOCASE");
  q.addBindValue(library); q.addBindValue(root); q.addBindValue(entry);
  if (!run(q, error)) return {};
  if (q.next()) return q.value(0).toString();
  fail(error, QStringLiteral("登记结果已发生变化，请重新查询项目。"));
  return {};
}
bool StyleLibraryStore::preserveProject(const QString &library, const QString &id, QString *error) {
  if (error) error->clear();
  const auto value = project(library, id, error);
  if (!value) { fail(error, QStringLiteral("项目不在此库中。")); return false; }
  if (value->storage == StorageMode::Managed) return true;
  const auto saved = ManagedStorage(m_database).preserve(value->root, ContentKind::Websites, {}, error);
  if (!saved) return false;
  QSqlQuery query(connection());
  query.prepare("UPDATE style_projects SET root_path=?,updated_at=? WHERE library_id=? AND id=? AND root_path=?");
  query.addBindValue(saved->path); query.addBindValue(now());
  query.addBindValue(library); query.addBindValue(id); query.addBindValue(value->root);
  if (!run(query, error)) return false;
  if (query.numRowsAffected() == 1) return true;
  fail(error, QStringLiteral("项目路径已变化，请刷新后重试。")); return false;
}
bool StyleLibraryStore::updateProject(const StyleProject &p, QString *error) {
  if (error)
    error->clear();
  const auto original = project(p.libraryId, p.id);
  if (!original || p.name.trimmed().isEmpty() || p.name.size() > 160 ||
      p.description.size() > 8000 ||
      !frontendStage(frontendStageKey(p.stage))) {
    fail(error, QStringLiteral("项目资料无效。"));
    return false;
  }
  if (!p.entry.isEmpty() &&
      (resolve(original->root, p.entry, error).isEmpty() ||
       !QStringList{"html", "htm"}.contains(
           QFileInfo(p.entry).suffix().toLower())))
    return false;
  const auto hash = stageFingerprint(original->root, p.entry, p.stage, error);
  if (!hash) return false;
  QSqlQuery q(connection());
  q.prepare("UPDATE style_projects SET "
            "name=?,description=?,stage=?,verified_hash=?,updated_at=?,entry_"
            "path=? WHERE "
            "library_id=? AND id=?");
  q.addBindValue(p.name.trimmed());
  q.addBindValue(p.description.isNull() ? QString("") : p.description);
  q.addBindValue(frontendStageKey(p.stage));
  q.addBindValue(*hash);
  q.addBindValue(now());
  q.addBindValue(p.entry.isNull() ? QString("") : p.entry);
  q.addBindValue(p.libraryId);
  q.addBindValue(p.id);
  return run(q, error) && q.numRowsAffected() == 1;
}
bool StyleLibraryStore::removeProject(const QString &library, const QString &id,
                                      QString *error) {
  QSqlQuery q(connection());
  q.prepare("DELETE FROM style_projects WHERE library_id=? AND id=?");
  q.addBindValue(library);
  q.addBindValue(id);
  return run(q, error) && q.numRowsAffected() == 1;
}
QList<StyleAsset> StyleLibraryStore::assets(const QString &library,
                                            const QString &projectId,
                                            QString *error) const {
  QList<StyleAsset> values;
  QSqlQuery q(connection());
  q.prepare(
      "SELECT a.id,a.project_id,a.name,a.relative_path,a.kind,a.description "
      "FROM style_assets a JOIN style_projects p ON p.id=a.project_id WHERE "
      "p.library_id=? AND p.id=? ORDER BY a.rowid");
  q.addBindValue(library);
  q.addBindValue(projectId);
  if (!run(q, error))
    return values;
  while (q.next())
    values.append({q.value(0).toString(), q.value(1).toString(),
                   q.value(2).toString(), q.value(3).toString(),
                   q.value(4).toString(), q.value(5).toString()});
  return values;
}
QString StyleLibraryStore::addAsset(const QString &library,
                                    const QString &projectId,
                                    const QString &path, const QString &name,
                                    const QString &kind,
                                    const QString &description,
                                    QString *error, bool *created) {
  if (created) *created = false;
  if (error)
    error->clear();
  const auto p = project(library, projectId, error);
  if (!p) {
    fail(error, QStringLiteral("项目不在此库中。"));
    return {};
  }
  const auto file = resolve(p->root, path, error);
  if (file.isEmpty()) return {};
  if (!QStringList{"reference", "image", "source"}.contains(kind)
      || name.trimmed().isEmpty() || name.size() > 160 || description.size() > 8000) {
    fail(error, QStringLiteral("素材名称、说明或分类无效。"));
    return {};
  }
  if (kind == "source" ? !StyleFiles::isSource(file) : !StyleFiles::isImage(file)) {
    fail(error, QStringLiteral("素材文件类型与所选分类不符。"));
    return {};
  }
  const auto relative = QDir(p->root).relativeFilePath(file);
  QSqlQuery q(connection());
  q.prepare(
      "SELECT id FROM style_assets WHERE project_id=? AND relative_path=? COLLATE NOCASE");
  q.addBindValue(projectId);
  q.addBindValue(relative);
  if (!run(q, error))
    return {};
  if (q.next())
    return q.value(0).toString();
  const auto id = uuid();
  q.prepare("INSERT INTO "
            "style_assets(id,project_id,name,relative_path,kind,description) "
            "VALUES(?,?,?,?,?,?) ON CONFLICT(project_id,relative_path) DO NOTHING");
  for (const auto &v :
       QStringList{id, projectId, name.trimmed(), relative, kind,
                   description.isNull() ? QString("") : description})
    q.addBindValue(v);
  if (!run(q, error)) return {};
  if (q.numRowsAffected() == 1) {
    if (created) *created = true;
    return id;
  }
  q.prepare("SELECT id FROM style_assets WHERE project_id=? AND relative_path=? COLLATE NOCASE");
  q.addBindValue(projectId); q.addBindValue(relative);
  if (!run(q, error)) return {};
  if (q.next()) return q.value(0).toString();
  fail(error, QStringLiteral("登记结果已发生变化，请重新查询素材。"));
  return {};
}
bool StyleLibraryStore::removeAsset(const QString &library, const QString &id,
                                    QString *error) {
  QSqlQuery q(connection());
  q.prepare("DELETE FROM style_assets WHERE id=? AND project_id IN(SELECT id "
            "FROM style_projects WHERE library_id=?)");
  q.addBindValue(id);
  q.addBindValue(library);
  return run(q, error) && q.numRowsAffected() == 1;
}
QString StyleLibraryStore::previewPath(const QString &library,
                                       const QString &id) const {
  return project(library, id)
             ? QDir(m_database.dataDirectory())
                   .filePath("styles/thumbnails/" + id + ".png")
             : QString();
}
QString StyleLibraryStore::ensureExample(const QString &library,
                                         const QString &root, QString *error,
                                         bool *created) {
  if (created)
    *created = false;
  for (const auto &p : projects(library))
    if (p.root.compare(QFileInfo(root).canonicalFilePath(),
                       Qt::CaseInsensitive) == 0 &&
        p.entry == "index.html")
      return p.id;
  auto db = connection();
  if (!db.transaction()) {
    fail(error, db.lastError().text());
    return {};
  }
  const auto id =
      addProject(library, {QStringLiteral("测试"), root, "index.html"}, error);
  if (id.isEmpty()) {
    db.rollback();
    return {};
  }
  if (addAsset(library, id, "assets/reference.png",
               QStringLiteral("月湾旅记 · 网页参考稿"), "reference",
               QStringLiteral("原创生成的桌面网页参考，用于与复刻页面对照。"),
               error)
          .isEmpty() ||
      addAsset(library, id, "assets/moonbay.png",
               QStringLiteral("月夜海湾 · 场景素材"), "image",
               QStringLiteral("原创生成的页面主视觉，HTML 直接引用原文件。"),
               error)
          .isEmpty()) {
    db.rollback();
    return {};
  }
  auto p = project(library, id);
  p->stage = FrontendStage::InProgress;
  p->description =
      QStringLiteral("月湾旅记：由生成参考稿复刻的纯前端旅行页面。包含收藏、分"
                     "类筛选、目的地明细、响应式布局；不连接后端。两张原图位于"
                     "素材页。阶段待实际网页验证后确认。");
  if (!updateProject(*p, error) || !db.commit()) {
    db.rollback();
    return {};
  }
  if (created)
    *created = true;
  return id;
}

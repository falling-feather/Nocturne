#include "MemoryLibrary.h"
#include "DocumentImporter.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>

namespace {
void fail(QString* error, const QString& text) { if (error) *error = text; }
bool validName(const QString& name)
{
    if (name.isEmpty() || name.size() > 160 || name == "." || name == "..") return false;
    for (const auto ch : name)
        if (ch == '/' || ch == '\\' || ch.category() == QChar::Other_Control) return false;
    return true;
}
bool inside(const QString& path, const QString& root)
{
    return path.compare(root, Qt::CaseInsensitive) == 0
        || path.startsWith(root + '/', Qt::CaseInsensitive);
}
}

QList<MemoryGroup> MemoryLibraryStore::groups(const QString& id, QString* error) const
{
    if (error) error->clear();
    const auto value = library(id, error);
    if (!value || !value->enabled || !contains(id, value->guideId)) {
        fail(error, QStringLiteral("资料库未共享或入口指引失效。")); return {};
    }
    QList<MemoryGroup> result;
    QSqlQuery query(connection());
    query.prepare("WITH RECURSIVE scope(id) AS (SELECT ? UNION ALL SELECT f.id FROM folders f JOIN scope s ON f.parent_id=s.id) "
                  "SELECT f.id,COALESCE(f.parent_id,0),f.name FROM folders f JOIN scope s ON f.id=s.id ORDER BY f.sort_order,f.id");
    query.addBindValue(value->rootId);
    if (!query.exec()) { fail(error, query.lastError().text()); return {}; }
    while (query.next()) result.append({query.value(0).toLongLong(), query.value(1).toLongLong(), query.value(2).toString(), false});
    return result;
}

std::optional<MemoryGroup> MemoryLibraryStore::createGroup(const QString& id, const QString& name,
    qint64 parentId, QString* error)
{
    if (error) error->clear();
    const auto value = library(id, error);
    const auto safe = name.simplified();
    if (!value || !registrationAllowed(id,parentId)) {
        fail(error, QStringLiteral("请用 list_groups 选择本资料库“项目”“资料架”或“知识库”及其下级作为父组，不能直接放到根目录。")); return {};
    }
    if (!validName(safe)) { fail(error, QStringLiteral("资料组名称须为 1—160 个字符，不能包含路径分隔符或控制字符。")); return {}; }
    auto db = connection();
    QSqlQuery query(db);
    if (!query.exec("BEGIN IMMEDIATE")) { fail(error, query.lastError().text()); return {}; }
    auto failed = [&]() -> std::optional<MemoryGroup> { fail(error, query.lastError().text()); db.rollback(); return {}; };
    // Recheck the scope inside the write transaction; a concurrent move cannot redirect this write.
    const auto current = library(id);
    if (!current || !registrationAllowed(id,parentId)) {
        db.rollback(); fail(error, QStringLiteral("资料组范围已变化，未创建。")); return {};
    }
    query.prepare("SELECT id,name FROM folders WHERE COALESCE(parent_id,0)=? AND name=? COLLATE NOCASE ORDER BY id LIMIT 1");
    query.addBindValue(parentId); query.addBindValue(safe);
    if (!query.exec()) return failed();
    if (query.next()) {
        const MemoryGroup group{query.value(0).toLongLong(), parentId, query.value(1).toString(), false};
        query.finish(); db.rollback(); return group;
    }
    query.finish();
    const auto now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    query.prepare("INSERT INTO folders(parent_id,name,sort_order,created_at,updated_at) "
                  "SELECT ?,?,COALESCE(MAX(sort_order),-1)+1,?,? FROM folders WHERE COALESCE(parent_id,0)=?");
    query.addBindValue(parentId); query.addBindValue(safe); query.addBindValue(now); query.addBindValue(now); query.addBindValue(parentId);
    if (!query.exec()) return failed();
    const auto key = query.lastInsertId().toLongLong(); query.finish();
    if (!db.commit()) { fail(error, db.lastError().text()); db.rollback(); return {}; }
    return MemoryGroup{key, parentId, safe, true};
}

std::optional<MemoryFolderImport> MemoryLibraryStore::importFolder(const QString& id, const QString& source,
    qint64 parentId, const QString& name, StorageMode mode, QString* error)
{
    QString localError;
    if (!error) error=&localError;
    if (error) error->clear();
    const auto value = library(id, error);
    if (!value || !registrationAllowed(id,parentId)) {
        fail(error, QStringLiteral("导入必须指定本资料库“项目”“资料架”或“知识库”及其下级父组；不能默认放到资料库根目录。")); return {};
    }
    if (!QDir::isAbsolutePath(source) || ManagedStorage::hasPathLink(source)) {
        fail(error, QStringLiteral("请提供不含链接的文件夹绝对路径。")); return {};
    }
    const auto info = QFileInfo(QDir::cleanPath(QDir::fromNativeSeparators(source)));
    const auto label = name.isEmpty() ? info.fileName() : name.simplified();
    if (!validName(label) || info.isRoot()) { fail(error, QStringLiteral("请选择具体的文档文件夹及有效资料组名称。")); return {}; }
    ManagedStorage storage(m_database);
    const auto saved = storage.fromSource(info.absoluteFilePath(), ContentKind::Documents);
    if (saved && mode == StorageMode::Linked) {
        fail(error, QStringLiteral("此目录已有夜航副本，请继续使用 managed，不会改回原目录或建立重复资料。")); return {};
    }
    const auto stored = storage.containing(info.absoluteFilePath());
    const auto data = QFileInfo(m_database.dataDirectory()).canonicalFilePath();
    if (inside(info.absoluteFilePath(), data) && (!stored || stored->kind != ContentKind::Documents)) {
        fail(error, QStringLiteral("不能导入夜航数据库、备份或未登记的内部目录。")); return {};
    }
    QString path = saved ? saved->path : info.canonicalFilePath();
    if (path.isEmpty() || !QFileInfo(path).isDir() || ManagedStorage::hasPathLink(path)
        || inside(data, path)) {
        fail(error, QStringLiteral("源目录或已有副本不可用，未建立空白替代资料。")); return {};
    }
    // Existing global source mappings may belong to another group. Never reuse them to escape this library.
    auto checkMappings = [&](const QString& root) {
        for (const auto& table : {QString("linked_folders"), QString("linked_sources")}) {
            const bool folders = table == "linked_folders";
            QSqlQuery query(connection());
            query.prepare("SELECT source_path," + QString(folders ? "folder_id" : "note_id") + " FROM " + table
                + " WHERE source_path=? COLLATE NOCASE OR substr(source_path,1,?)=? COLLATE NOCASE");
            query.addBindValue(root); query.addBindValue(root.size()+1); query.addBindValue(root+'/');
            if (!query.exec()) { fail(error, query.lastError().text()); return false; }
            while (query.next()) {
                const auto key = query.value(1).toLongLong();
                if (folders ? !containsFolder(id,key) : !contains(id,key)) {
                    fail(error, QStringLiteral("已有目录或文章属于其他资料组，或已删除；未移动、恢复或覆盖原记录。")); return false;
                }
                if (folders && query.value(0).toString().compare(root,Qt::CaseInsensitive)==0) {
                    for (const auto& group : m_database.listFolders())
                        if (group.id==key && group.parentId!=parentId) {
                            fail(error, QStringLiteral("此目录已登记为组 %1，父组 %2；请用 list_groups 核对原位置，不会自动移动或重复导入。")
                                .arg(group.id).arg(group.parentId)); return false;
                        }
                }
            }
        }
        return true;
    };
    if ((mode == StorageMode::Linked || saved || stored) && !checkMappings(path)) return {};
    // This shared scanner validates link boundaries and the existing document copy budget.
    const auto resources = DocumentImporter::localResources(path, error);
    if (error && !error->isEmpty()) return {};
    if (mode == StorageMode::Managed) {
        const auto copy = storage.preserve(info.absoluteFilePath(), ContentKind::Documents, resources, error);
        if (!copy) return {};
        path = copy->path;
    }
    if (!checkMappings(path)) return {};
    const auto before = m_database.listFolders(error);
    const auto folder = m_database.ensureLinkedFolder(path,label,parentId,error,id);
    if (!folder || !containsFolder(id,folder)) return {};
    MemoryFolderImport result;
    result.group={folder,parentId,label,true}; result.source=info.absoluteFilePath(); result.path=path; result.storage=mode;
    for (const auto& f : before) if (f.id==folder) result.group={f.id,f.parentId,f.name,false};
    DocumentImporter worker({path},parentId,nullptr,true,label);
    worker.setLibraryScope(id);
    worker.runWithDatabase(m_database);
    result.imported=worker.imported; result.skipped=worker.skipped; result.errors=worker.errors;
    return result;
}

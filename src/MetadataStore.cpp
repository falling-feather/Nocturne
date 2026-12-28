#include "MetadataStore.h"
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

namespace
{
struct Choice
{
    const char *key;
    const char *label;
};
const Choice stages[] = {{"unspecified", "未设置"},
                         {"idea", "构思中"},
                         {"in_progress", "推进中"},
                         {"completed", "已完成"},
                         {"paused", "暂缓"}};
const Choice purposes[] = {{"unspecified", "未分类"},         {"own_project", "我的项目"},
                           {"reference_project", "参考项目"}, {"reference_material", "参考资料"},
                           {"knowledge", "知识笔记"},         {"archive", "归档资料"}};
template <class E, size_t N> QString keyFor(E value, const Choice (&choices)[N])
{
    const auto i = int(value);
    return i >= 0 && i < int(N) ? QString::fromLatin1(choices[i].key) : QString();
}
template <class E, size_t N> QString labelFor(E value, const Choice (&choices)[N])
{
    const auto i = int(value);
    return i >= 0 && i < int(N) ? QString::fromUtf8(choices[i].label) : QString();
}
template <class E, size_t N> std::optional<E> fromKey(const QString &key, const Choice (&choices)[N])
{
    for (size_t i = 0; i < N; ++i)
        if (key == choices[i].key)
            return E(i);
    return {};
}
template <class E, size_t N> QList<E> values(const Choice (&)[N])
{
    QList<E> result;
    for (size_t i = 0; i < N; ++i)
        result.append(E(i));
    return result;
}
QString sqlChoices(const QList<QString> &choices)
{
    QStringList quoted;
    for (const auto &key : choices)
        quoted.append("'" + key + "'");
    return quoted.join(',');
}
bool failed(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}
QString table(ItemKey key)
{
    return key.kind == ItemKind::Folder ? "folder_attributes" : "note_attributes";
}
QString column(ItemKey key)
{
    return key.kind == ItemKind::Folder ? "folder_id" : "note_id";
}
} // namespace
QString stageKey(WorkStage value)
{
    return keyFor(value, stages);
}
QString stageLabel(WorkStage value)
{
    return labelFor(value, stages);
}
QString purposeKey(MaterialPurpose value)
{
    return keyFor(value, purposes);
}
QString purposeLabel(MaterialPurpose value)
{
    return labelFor(value, purposes);
}
std::optional<WorkStage> stageFromKey(const QString &key)
{
    return fromKey<WorkStage>(key, stages);
}
std::optional<MaterialPurpose> purposeFromKey(const QString &key)
{
    return fromKey<MaterialPurpose>(key, purposes);
}
QList<WorkStage> workStages()
{
    return values<WorkStage>(stages);
}
QList<MaterialPurpose> materialPurposes()
{
    return values<MaterialPurpose>(purposes);
}

QSqlDatabase MetadataStore::connection() const
{
    return QSqlDatabase::database(m_database.connectionName_, false);
}
bool MetadataStore::initialize(QSqlDatabase &database, QString *error)
{
    QList<QString> stageKeys, purposeKeys;
    for (auto v : workStages())
        stageKeys.append(stageKey(v));
    for (auto v : materialPurposes())
        purposeKeys.append(purposeKey(v));
    for (const auto kind : {ItemKind::Folder, ItemKind::Note})
    {
        const ItemKey key{kind, 0};
        QSqlQuery query(database);
        if (!query.exec("CREATE TABLE IF NOT EXISTS " + table(key) + "(" + column(key) +
                        " INTEGER PRIMARY KEY REFERENCES " +
                        (kind == ItemKind::Folder ? "folders" : "notes") +
                        "(id) ON DELETE CASCADE,stage TEXT CHECK(stage IN (" + sqlChoices(stageKeys) +
                        ")),purpose TEXT CHECK(purpose IN (" + sqlChoices(purposeKeys) + ")))"))
            return failed(error, query.lastError().text());
    }
    QSqlQuery query(database);
    const QStringList schema = {
        "CREATE TABLE IF NOT EXISTS item_relations(from_folder INTEGER REFERENCES folders(id) ON DELETE "
        "CASCADE,from_note INTEGER REFERENCES notes(id) ON DELETE CASCADE,to_folder INTEGER REFERENCES "
        "folders(id) ON DELETE CASCADE,to_note INTEGER REFERENCES notes(id) ON DELETE "
        "CASCADE,CHECK((from_folder IS NOT NULL)+(from_note IS NOT NULL)=1),CHECK((to_folder IS NOT "
        "NULL)+(to_note IS NOT NULL)=1),CHECK((from_folder IS NOT NULL AND to_note IS NOT NULL) OR "
        "((from_folder IS NULL)=(to_folder IS NULL) AND "
        "COALESCE(from_folder,from_note)<COALESCE(to_folder,to_note))))",
        "CREATE UNIQUE INDEX IF NOT EXISTS item_relations_pair ON "
        "item_relations(COALESCE(from_folder,0),COALESCE(from_note,0),COALESCE(to_folder,0),COALESCE(to_note,"
        "0))"};
    for (const auto &sql : schema)
        if (!query.exec(sql))
            return failed(error, query.lastError().text());
    return true;
}
bool MetadataStore::exists(ItemKey item) const
{
    if (item.id <= 0 || (item.kind != ItemKind::Note && item.kind != ItemKind::Folder))
        return false;
    QSqlQuery query(connection());
    query.prepare(item.kind == ItemKind::Folder ? "SELECT 1 FROM folders WHERE id=?"
                                                : "SELECT 1 FROM notes WHERE id=? AND deleted_at IS NULL");
    query.addBindValue(item.id);
    return query.exec() && query.next();
}
ItemMetadata MetadataStore::attributes(ItemKey item, QString *error) const
{
    if (error)
        error->clear();
    QSqlQuery query(connection());
    query.prepare("SELECT stage,purpose FROM " + table(item) + " WHERE " + column(item) + "=?");
    query.addBindValue(item.id);
    if (!query.exec())
    {
        failed(error, query.lastError().text());
        return {};
    }
    if (!query.next())
        return {};
    return {query.value(0).isNull() ? std::nullopt : stageFromKey(query.value(0).toString()),
            query.value(1).isNull() ? std::nullopt : purposeFromKey(query.value(1).toString())};
}
bool MetadataStore::setAttributes(ItemKey item, const ItemMetadata &value, QString *error)
{
    if (error)
        error->clear();
    if ((value.stage && stageKey(*value.stage).isEmpty()) ||
        (value.purpose && purposeKey(*value.purpose).isEmpty()))
        return failed(error, QStringLiteral("属性值无效。"));
    auto db = connection();
    QSqlQuery query(db);
    // A savepoint also participates in a caller-owned batch transaction; a
    // single-item save still commits atomically when no outer transaction exists.
    if (!query.exec("SAVEPOINT nocturne_attributes"))
        return failed(error, query.lastError().text());
    auto abort = [&](const QString &text) {
        QSqlQuery rollback(db);
        if (!rollback.exec("ROLLBACK TO nocturne_attributes") ||
            !rollback.exec("RELEASE nocturne_attributes"))
            return failed(error, text + QStringLiteral("；属性回滚失败：") + rollback.lastError().text());
        return failed(error, text);
    };
    if (!exists(item))
        return abort(QStringLiteral("笔记或目录不存在。"));
    QString localError;
    const auto old = attributes(item, &localError);
    if (!localError.isEmpty())
        return abort(localError);
    if (old.stage == value.stage && old.purpose == value.purpose)
    {
        if (!query.exec("RELEASE nocturne_attributes"))
            return abort(query.lastError().text());
        return true;
    }
    if (!value.stage && !value.purpose)
    {
        query.prepare("DELETE FROM " + table(item) + " WHERE " + column(item) + "=?");
        query.addBindValue(item.id);
    }
    else
    {
        query.prepare("INSERT INTO " + table(item) + "(" + column(item) +
                      ",stage,purpose) VALUES(?,?,?) ON CONFLICT(" + column(item) +
                      ") DO UPDATE SET stage=excluded.stage,purpose=excluded.purpose");
        query.addBindValue(item.id);
        query.addBindValue(value.stage ? QVariant(stageKey(*value.stage)) : QVariant());
        query.addBindValue(value.purpose ? QVariant(purposeKey(*value.purpose)) : QVariant());
    }
    if (!query.exec())
        return abort(query.lastError().text());
    if (!query.exec("RELEASE nocturne_attributes"))
        return abort(query.lastError().text());
    return true;
}
bool MetadataStore::setRelation(ItemKey from, ItemKey to, bool linked, QString *error)
{
    if (error)
        error->clear();
    if (from == to)
        return failed(error, QStringLiteral("不能关联到自身。"));
    if (to < from)
        std::swap(from, to);
    auto db = connection();
    QSqlQuery query(db);
    if (!query.exec("BEGIN IMMEDIATE"))
        return failed(error, query.lastError().text());
    auto abort = [&](const QString &text) {
        db.rollback();
        return failed(error, text);
    };
    if (!exists(from) || !exists(to))
        return abort(QStringLiteral("关联目标不存在或已删除。"));
    if (linked)
        query.prepare(
            "INSERT OR IGNORE INTO item_relations(from_folder,from_note,to_folder,to_note) VALUES(?,?,?,?)");
    else
        query.prepare("DELETE FROM item_relations WHERE from_folder IS ? AND from_note IS ? AND to_folder IS "
                      "? AND to_note IS ?");
    query.addBindValue(from.kind == ItemKind::Folder ? QVariant(from.id) : QVariant());
    query.addBindValue(from.kind == ItemKind::Note ? QVariant(from.id) : QVariant());
    query.addBindValue(to.kind == ItemKind::Folder ? QVariant(to.id) : QVariant());
    query.addBindValue(to.kind == ItemKind::Note ? QVariant(to.id) : QVariant());
    if (!query.exec())
        return abort(query.lastError().text());
    if (!db.commit())
        return abort(db.lastError().text());
    return true;
}
QList<ItemRelation> MetadataStore::relations(QString *error) const
{
    if (error)
        error->clear();
    QSqlQuery query(connection());
    QList<ItemRelation> result;
    if (!query.exec(
            "SELECT r.from_folder,r.from_note,r.to_folder,r.to_note FROM item_relations r LEFT JOIN notes a "
            "ON a.id=r.from_note LEFT JOIN notes b ON b.id=r.to_note WHERE (r.from_note IS NULL OR "
            "a.deleted_at IS NULL) AND (r.to_note IS NULL OR b.deleted_at IS NULL) ORDER BY r.rowid"))
    {
        failed(error, query.lastError().text());
        return {};
    }
    while (query.next())
        result.append(ItemRelation{{query.value(0).isNull() ? ItemKind::Note : ItemKind::Folder,
                                    query.value(query.value(0).isNull() ? 1 : 0).toLongLong()},
                                   {query.value(2).isNull() ? ItemKind::Note : ItemKind::Folder,
                                    query.value(query.value(2).isNull() ? 3 : 2).toLongLong()}});
    return result;
}
MetadataResolver::MetadataResolver(const QList<FolderRecord> &folders)
{
    for (const auto &f : folders)
        m_folders.insert(f.id, f);
}
EffectiveMetadata MetadataResolver::resolve(const ItemMetadata &own, qint64 parentFolder) const
{
    EffectiveMetadata value;
    bool stageSet = own.stage.has_value(), purposeSet = own.purpose.has_value();
    if (stageSet)
        value.stage = *own.stage;
    if (purposeSet)
        value.purpose = *own.purpose;
    QSet<qint64> visited;
    while (parentFolder > 0 && (!stageSet || !purposeSet) && m_folders.contains(parentFolder) &&
           !visited.contains(parentFolder))
    {
        visited.insert(parentFolder);
        const auto f = m_folders.value(parentFolder);
        if (!stageSet && f.metadata.stage)
        {
            stageSet = true;
            value.stage = *f.metadata.stage;
            value.stageFolder = f.id;
        }
        if (!purposeSet && f.metadata.purpose)
        {
            purposeSet = true;
            value.purpose = *f.metadata.purpose;
            value.purposeFolder = f.id;
        }
        parentFolder = f.parentId;
    }
    return value;
}
EffectiveMetadata MetadataResolver::folder(qint64 id) const
{
    const auto f = m_folders.value(id);
    auto result = resolve(f.metadata, f.parentId);
    if (f.metadata.stage)
        result.stageFolder = f.id;
    if (f.metadata.purpose)
        result.purposeFolder = f.id;
    return result;
}

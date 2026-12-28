#pragma once
#include <QList>
#include <QMetaType>
#include <QString>
#include <optional>

enum class ItemKind
{
    Folder,
    Note
};
struct ItemKey
{
    ItemKind kind = ItemKind::Note;
    qint64 id = 0;
    bool operator==(const ItemKey &other) const
    {
        return kind == other.kind && id == other.id;
    }
    bool operator<(const ItemKey &other) const
    {
        return kind != other.kind ? kind < other.kind : id < other.id;
    }
};
inline size_t qHash(const ItemKey &key, size_t seed = 0)
{
    return qHashMulti(seed, int(key.kind), key.id);
}
Q_DECLARE_METATYPE(ItemKey)

enum class WorkStage
{
    Unspecified,
    Idea,
    InProgress,
    Completed,
    Paused
};
enum class MaterialPurpose
{
    Unspecified,
    OwnProject,
    ReferenceProject,
    ReferenceMaterial,
    Knowledge,
    Archive
};
struct ItemMetadata
{
    // nullopt inherits; Unspecified explicitly stops inheritance for that field.
    std::optional<WorkStage> stage;
    std::optional<MaterialPurpose> purpose;
};
struct EffectiveMetadata
{
    WorkStage stage = WorkStage::Unspecified;
    MaterialPurpose purpose = MaterialPurpose::Unspecified;
    qint64 stageFolder = 0, purposeFolder = 0;
};
struct MetadataFilter
{
    std::optional<WorkStage> stage;
    std::optional<MaterialPurpose> purpose;
    bool active() const
    {
        return stage.has_value() || purpose.has_value();
    }
    bool matches(const EffectiveMetadata &value) const
    {
        return (!stage || *stage == value.stage) && (!purpose || *purpose == value.purpose);
    }
};
struct ItemRelation
{
    ItemKey from, to;
};
QString stageKey(WorkStage value);
QString stageLabel(WorkStage value);
QString purposeKey(MaterialPurpose value);
QString purposeLabel(MaterialPurpose value);
std::optional<WorkStage> stageFromKey(const QString &key);
std::optional<MaterialPurpose> purposeFromKey(const QString &key);
QList<WorkStage> workStages();
QList<MaterialPurpose> materialPurposes();

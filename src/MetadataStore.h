#pragma once
#include "Database.h"
#include <QHash>
#include <QSqlDatabase>

class MetadataStore
{
  public:
    explicit MetadataStore(Database &db) : m_database(db) {}
    static bool initialize(QSqlDatabase &database, QString *error);
    ItemMetadata attributes(ItemKey item, QString *error = nullptr) const;
    bool setAttributes(ItemKey item, const ItemMetadata &value, QString *error = nullptr);
    bool setRelation(ItemKey from, ItemKey to, bool linked, QString *error = nullptr);
    QList<ItemRelation> relations(QString *error = nullptr) const;
    bool exists(ItemKey item) const;

  private:
    QSqlDatabase connection() const;
    Database &m_database;
};

// Resolves each field separately from the nearest explicit ancestor. It uses
// summary metadata only; no article bodies, SQL per node, or file reads.
class MetadataResolver
{
  public:
    explicit MetadataResolver(const QList<FolderRecord> &folders);
    EffectiveMetadata resolve(const ItemMetadata &own, qint64 parentFolder) const;
    EffectiveMetadata folder(qint64 id) const;

  private:
    QHash<qint64, FolderRecord> m_folders;
};

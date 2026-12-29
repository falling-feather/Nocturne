#pragma once
#include "Database.h"
#include "MemoryLibrary.h"
#include <QTreeWidget>
#include <QHash>
#include <QSet>

// A page still called "新笔记" is told apart by how it begins.
QString openingWords(const NoteSummary& note);
QString noteLabel(const NoteSummary& note);

class NotebookItem final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    QVariant data(int role) const { return QTreeWidgetItem::data(0, role); }
    void setData(int role, const QVariant& value) { QTreeWidgetItem::setData(0, role, value); }
    void setText(const QString& text) { QTreeWidgetItem::setText(0, text.section('\n', 0, 0)); setToolTip(0, text); }
    bool isFolder() const { return data(Qt::UserRole + 100).toBool(); }
    void updateNote(const NoteSummary& note, bool pinned);
};

class NotebookTree final : public QTreeWidget {
    Q_OBJECT
public:
    enum class Refresh { Collapse, Preserve, Reveal, Search, Filter };
    explicit NotebookTree(QWidget* parent = nullptr);
    void rebuildFolders(const QList<FolderRecord>& folders, Refresh mode = Refresh::Collapse);
    void addNote(const NoteSummary& note, const EffectiveMetadata& metadata = {}, bool pinned = false);
    void updateNote(const NoteSummary& note);
    const QList<NoteSummary>& summaries() const { return m_notes; }
    int rowForNote(qint64 id) const { return m_noteRows.value(id, -1); }
    EffectiveMetadata effectiveMetadata(qint64 id) const { return m_rows.value(rowForNote(id)).metadata; }
    void finishRebuild(bool searching,const QSet<qint64>& matchingFolders={});
    void refreshTheme();
    void setMemoryLibraries(const QList<MemoryLibraryRecord>& libraries);
    int count() const { return m_notes.size(); }
    NotebookItem* item(int row);
    NotebookItem* currentItem() const { return static_cast<NotebookItem*>(QTreeWidget::currentItem()); }
    NotebookItem* itemAt(const QPoint& point) const { return static_cast<NotebookItem*>(QTreeWidget::itemAt(point)); }
    void setCurrentRow(int row, bool reveal = true);
    void collapseFolders();
    QString folderPath(qint64 id) const;
    bool inFolder(qint64 folderId, qint64 scope) const;
signals:
    void moveRequested(bool folder, qint64 id, qint64 parentId);
    void filesDropped(const QStringList& files, qint64 parentId);
protected:
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override;
    void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override;
    void dropEvent(QDropEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    struct Row {
        NotebookItem* item = nullptr;
        qint64 folder = 0;
        EffectiveMetadata metadata;
        bool pinned = false;
    };
    NotebookItem* createItem(int row);
    void populateFolder(qint64 folderId);
    QHash<qint64, NotebookItem*> m_folders;
    QList<NoteSummary> m_notes;
    QList<Row> m_rows;
    QHash<qint64, QList<int>> m_pending;
    QHash<qint64, int> m_noteRows;
    QSet<qint64> m_rebuildExpanded;
    Refresh m_refreshMode = Refresh::Collapse;
    bool m_restoring = false;
    bool m_selectionScrollAllowed = true;
    QIcon m_noteIcon;
    QList<MemoryLibraryRecord> m_memoryLibraries;
};

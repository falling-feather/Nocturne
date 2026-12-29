#include "NotebookTree.h"
#include "NocturneStyle.h"
#include "Appearance.h"
#include <QPainter>
#include <QHeaderView>
#include <QSettings>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QKeyEvent>
#include <QScopedValueRollback>
#include <functional>
#include <utility>

namespace {
class DirectoryDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return QSize(0, NocturneUi::profile().compact ? 30 : 39);
    }
};
}

QString openingWords(const NoteSummary& note)
{
    const auto title = note.title.trimmed();
    if (!title.isEmpty() && title != QStringLiteral("新笔记")) return {};
    return note.excerpt.simplified().left(28);
}

QString noteLabel(const NoteSummary& note)
{
    const auto title = note.title.trimmed().isEmpty() ? QStringLiteral("无标题笔记") : note.title.simplified();
    const auto words = openingWords(note);
    return words.isEmpty() ? title : title + QStringLiteral("：") + words;
}

NotebookTree::NotebookTree(QWidget* parent) : QTreeWidget(parent)
{
    setColumnCount(2); setHeaderHidden(true); setRootIsDecorated(true);
    header()->setStretchLastSection(false);
    setIndentation(18); setUniformRowHeights(true); setAnimated(false);
    setItemDelegate(new DirectoryDelegate(this));
    setSelectionMode(QAbstractItemView::SingleSelection);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setDragEnabled(true); setAcceptDrops(true); setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::InternalMove); setDefaultDropAction(Qt::MoveAction);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(1, QHeaderView::Fixed); header()->resizeSection(1, 32);
    QSettings().remove("navigation/expandedFoldersV2");
    connect(this, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* folder) {
        if (folder && folder->data(0, Qt::UserRole + 100).toBool())
            populateFolder(folder->data(0, Qt::UserRole).toLongLong());
    });
    connect(this, &QTreeWidget::itemEntered, this, [this](QTreeWidgetItem* item) {
        if (!item || item->data(0, Qt::UserRole + 100).toBool()) return;
        const int index = rowForNote(item->data(0, Qt::UserRole).toLongLong());
        if (index < 0) return;
        const auto& summary = m_notes.at(index);
        const auto& row = m_rows.at(index);
        const auto when = summary.updatedAt.toLocalTime().toString(QStringLiteral("MM-dd HH:mm"));
        item->setToolTip(0, QStringLiteral("%1\n%2\n%3 · %4  %5")
            .arg(item->text(0), summary.excerpt.left(80), stageLabel(row.metadata.stage),
                 purposeLabel(row.metadata.purpose), when));
    });
    connect(this,&QTreeWidget::itemCollapsed,this,[this](QTreeWidgetItem* item) {
        if (m_restoring || !item) return;
        QScopedValueRollback<bool> guard(m_restoring,true);
        std::function<void(QTreeWidgetItem*)> collapseChildren=[&](QTreeWidgetItem* parent) {
            for(int i=0;i<parent->childCount();++i){auto* child=parent->child(i);child->setExpanded(false);collapseChildren(child);}
        };
        collapseChildren(item);
    });
}

void NotebookTree::drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                           const QModelIndex& index) const
{
    using namespace NocturneUi;
    auto* item = static_cast<NotebookItem*>(itemFromIndex(index));
    if (!item) return;
    const auto& t = theme();
    const bool folder = item->isFolder(), selected = item->isSelected();
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const auto row = QRect(0,option.rect.y(),viewport()->width(),option.rect.height());
    const int mid = row.center().y();
    int indent = 0;
    for (auto* parent = item->parent(); parent; parent=parent->parent()) indent += indentation();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (selected || hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? t.selected : t.hover);
        painter->drawRoundedRect(row.adjusted(0,1,-1,-1),8,8);
    }
    int textLeft = indent + 25;
    if (folder) {
        if (item->childCount() || item->childIndicatorPolicy()==QTreeWidgetItem::ShowIndicator)
            icon(item->isExpanded()?Glyph::Chevron:Glyph::ArrowRight).paint(painter,indent+3,mid-6,13,13);
        // Ordinary folders need no picture; shared AI libraries keep their compass.
        if (item->data(Qt::UserRole + 101).toBool()) {
            item->icon(0).paint(painter,QRect(textLeft,mid-8,16,16));
            textLeft += 23;
        }
    } else {
        // Notes are waypoints on a course; the lit one is where you are.
        const qreal x = indent - indentation() + 9.5, y = mid + .5;
        const auto* parent = item->parent();
        const bool last = !parent || parent->child(parent->childCount()-1) == item;
        textLeft = indent - indentation() + 25;
        painter->setPen(QPen(t.border,1));
        painter->drawLine(QPointF(x,row.top()),QPointF(x,y-5));
        if (!last) painter->drawLine(QPointF(x,y+5),QPointF(x,row.bottom()+1));
        if (selected) {
            QRadialGradient light(QPointF(x,y),10);
            QColor glow = t.accent;
            glow.setAlpha(110); light.setColorAt(0,glow);
            glow.setAlpha(0); light.setColorAt(1,glow);
            painter->setPen(Qt::NoPen);
            painter->setBrush(light);
            painter->drawEllipse(QPointF(x,y),10,10);
            painter->setBrush(t.accent);
            painter->drawEllipse(QPointF(x,y),3.4,3.4);
        } else {
            painter->setPen(QPen(hovered ? t.text : t.muted,1.1));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(QPointF(x,y),2.7,2.7);
        }
    }
    QFont font(sansFamily());
    font.setPixelSize(profile().compact ? 13 : 14);
    font.setWeight(folder ? QFont::Medium : QFont::Normal);
    painter->setFont(font);
    painter->setPen(selected || folder ? t.heading : t.text);
    const auto count = item->text(1);
    const int labelWidth = count.isEmpty() ? 10 : painter->fontMetrics().horizontalAdvance(count)+19;
    const auto textBox = row.adjusted(textLeft,0,-labelWidth,0);
    painter->drawText(textBox,Qt::AlignLeft|Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(item->text(0),Qt::ElideRight,qMax(0,textBox.width())));
    if (const auto words = item->data(NocturneUi::NoteTitleRole + 1).toString(); !folder && !words.isEmpty()) {
        const int taken = painter->fontMetrics().horizontalAdvance(item->text(0)) + 10;
        painter->setPen(t.muted);
        painter->drawText(textBox.adjusted(taken,0,0,0),Qt::AlignLeft|Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(words,Qt::ElideRight,qMax(0,textBox.width()-taken)));
    }
    if (!count.isEmpty()) {
        font.setFamily(instrumentFamily());
        font.setWeight(QFont::Normal);
        font.setPixelSize(12);
        painter->setFont(font);
        painter->setPen(t.muted);
        painter->drawText(row.adjusted(0,0,-9,0),Qt::AlignRight|Qt::AlignVCenter,count);
    }
    painter->restore();
}

void NotebookTree::rebuildFolders(const QList<FolderRecord>& folders, Refresh mode)
{
    m_refreshMode=mode;
    m_rebuildExpanded.clear();
    if(mode==Refresh::Preserve)
        for(auto* item:m_folders){
            bool visible=item->isExpanded()&&!item->isHidden();
            for(auto* parent=item->parent();parent&&visible;parent=parent->parent())visible=parent->isExpanded()&&!parent->isHidden();
            if(visible)m_rebuildExpanded.insert(item->data(Qt::UserRole).toLongLong());
        }
    m_restoring = true;
    clear();
    m_notes.clear();
    m_rows.clear();
    m_noteRows.clear();
    m_pending.clear();
    m_folders.clear();
    const QIcon folderIcon = NocturneUi::icon(NocturneUi::Glyph::Folder);
    m_noteIcon = NocturneUi::icon(NocturneUi::Glyph::Notebook);
    QHash<qint64, qint64> parents;
    auto addFolder = [&](qint64 id, const QString& name) {
        auto* item = new NotebookItem;
        item->setText(name); item->setData(Qt::UserRole, id);
        item->setData(Qt::UserRole + 100, true); item->setIcon(0, folderIcon);
        if (id == 0) item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
        item->setForeground(1, NocturneUi::theme().muted);
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        m_folders.insert(id, item);
    };
    for (const auto& folder : folders) { addFolder(folder.id, folder.name); parents.insert(folder.id, folder.parentId); }
    for (const auto& folder : folders) {
        qint64 parent = folder.parentId;
        QSet<qint64> seen{folder.id};
        for (qint64 walk = parent; walk > 0; walk = parents.value(walk)) {
            if (seen.contains(walk)) { parent = 0; break; }
            seen.insert(walk);
        }
        if (parent > 0 && m_folders.contains(parent)) m_folders[parent]->addChild(m_folders[folder.id]);
        else addTopLevelItem(m_folders[folder.id]);
    }
    addFolder(0, QStringLiteral("未分组"));
    addTopLevelItem(m_folders[0]);
}
void NotebookItem::updateNote(const NoteSummary& note, bool pinned)
{
    const auto trimmed = note.title.trimmed();
    const auto title = trimmed.isEmpty() ? QStringLiteral("无标题笔记") : trimmed;
    QTreeWidgetItem::setText(0, pinned ? QStringLiteral("★ ") + title : title);
    setData(NocturneUi::NoteTitleRole, title);
    setData(NocturneUi::NoteTitleRole + 1, openingWords(note));
    setData(Qt::UserRole + 1, note.bodyRevision);
    setData(Qt::UserRole + 3, note.folderId);
    setData(Qt::UserRole + 4, note.kind);
}

void NotebookTree::addNote(const NoteSummary& note, const EffectiveMetadata& metadata, bool pinned)
{
    const qint64 folderId = m_folders.contains(note.folderId) ? note.folderId : 0;
    const int index = int(m_notes.size());
    m_noteRows.insert(note.id, index);
    m_pending[folderId].append(index);
    m_notes.append(note);
    m_rows.append(Row{nullptr, folderId, metadata, pinned});
}

void NotebookTree::updateNote(const NoteSummary& note)
{
    const int index = rowForNote(note.id);
    if (index < 0) return;
    const auto metadata = m_notes.at(index).metadata;
    m_notes[index] = note;
    m_notes[index].metadata = metadata;
    const auto& row = m_rows.at(index);
    if (row.item) row.item->updateNote(note, row.pinned);
}

NotebookItem* NotebookTree::createItem(int index)
{
    const auto& note = m_notes.at(index);
    auto& row = m_rows[index];
    auto* item = new NotebookItem;
    row.item = item;
    item->setData(Qt::UserRole, note.id);
    item->updateNote(note, row.pinned);
    item->setIcon(0, m_noteIcon);
    item->setFlags((item->flags() | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);
    return item;
}

void NotebookTree::populateFolder(qint64 folderId)
{
    const auto indexes = m_pending.take(folderId);
    if (indexes.isEmpty()) return;
    auto* folder = m_folders.value(folderId);
    // Only the current note may already be present. Insert its siblings on
    // either side without detaching the selection or expanding descendants.
    QList<QTreeWidgetItem*> batch;
    auto insert = [&](int position) {
        if (batch.isEmpty()) return;
        folder->insertChildren(position, batch);
        for (auto* item : std::as_const(batch)) item->setFirstColumnSpanned(true);
        batch.clear();
    };
    for (int index : indexes) {
        if (auto* existing = m_rows.at(index).item)
            insert(folder->indexOfChild(existing));
        else
            batch.append(createItem(index));
    }
    insert(folder->childCount());
}

NotebookItem* NotebookTree::item(int row)
{
    if (row < 0 || row >= m_rows.size()) return nullptr;
    if (!m_rows.at(row).item) populateFolder(m_rows.at(row).folder);
    return m_rows.at(row).item;
}
void NotebookTree::finishRebuild(bool searching,const QSet<qint64>& matchingFolders)
{
    std::function<int(NotebookItem*)> visit = [&](NotebookItem* item) {
        const qint64 id = item->data(Qt::UserRole).toLongLong();
        int count = m_pending.value(id).size();
        bool hasVisibleChild = count > 0;
        if (hasVisibleChild)
            item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        for (int i = 0; i < item->childCount(); ++i) {
            auto* child = static_cast<NotebookItem*>(item->child(i));
            count += child->isFolder() ? visit(child) : 1;
            hasVisibleChild|=!child->isHidden();
        }
        item->QTreeWidgetItem::setText(1, QString::number(count));
        item->setHidden(searching&&count==0&&!hasVisibleChild&&!matchingFolders.contains(id));
        const bool expand = (searching && m_refreshMode == Refresh::Search && count > 0)
            || (m_refreshMode == Refresh::Filter && hasVisibleChild && !matchingFolders.contains(id))
            || m_rebuildExpanded.contains(id);
        if (expand) populateFolder(id);
        item->setExpanded(expand);
        return count;
    };
    for (int i = 0; i < topLevelItemCount(); ++i) visit(static_cast<NotebookItem*>(topLevelItem(i)));
    m_restoring = false;
}
void NotebookTree::setCurrentRow(int row, bool reveal)
{
    if (row < 0 || row >= m_rows.size()) return;
    const auto& entry = m_rows.at(row);
    if (!reveal && !entry.item) {
        auto* folder = m_folders.value(entry.folder);
        if (folder->childCount() && !static_cast<NotebookItem*>(folder->child(folder->childCount()-1))->isFolder()) {
            populateFolder(entry.folder);
        } else {
            auto* selected = createItem(row);
            folder->addChild(selected);
            selected->setFirstColumnSpanned(true);
        }
    }
    auto* selected = item(row);
    if (!selected) return;
    {
        // QTreeView scrolls a changed selection into view and expands its parents.
        // A refreshed selection must not reveal a previously collapsed path.
        QScopedValueRollback<bool> guard(m_selectionScrollAllowed, reveal);
        selectionModel()->setCurrentIndex(indexFromItem(selected), QItemSelectionModel::ClearAndSelect);
    }
    if (!reveal) return;
    for (auto* parent = selected->parent(); parent; parent = parent->parent()) {
        populateFolder(parent->data(0, Qt::UserRole).toLongLong());
        parent->setExpanded(true);
    }
    scrollToItem(selected);
}
void NotebookTree::scrollTo(const QModelIndex& index, ScrollHint hint)
{
    if (m_selectionScrollAllowed) QTreeWidget::scrollTo(index, hint);
}
void NotebookTree::collapseFolders()
{
    QScopedValueRollback<bool> guard(m_restoring,true);
    m_rebuildExpanded.clear();
    collapseAll();
}
bool NotebookTree::inFolder(qint64 folderId, qint64 scope) const
{
    if (scope == Database::AllFolders) return true;
    if (scope == Database::UnfiledFolder) return folderId == Database::UnfiledFolder;
    const auto* project = m_folders.value(scope);
    for (const QTreeWidgetItem* item = m_folders.value(folderId); item; item = item->parent())
        if (item == project) return true;
    return false;
}
QString NotebookTree::folderPath(qint64 id) const
{
    QStringList names;
    for(auto* item=m_folders.value(id);item;item=static_cast<NotebookItem*>(item->parent()))names.prepend(item->text(0));
    return names.join(QStringLiteral(" / "));
}
void NotebookTree::keyPressEvent(QKeyEvent* event)
{
    if(event->key()==Qt::Key_Asterisk){
        if(auto* item=currentItem();item&&item->isFolder())item->setExpanded(true);
        event->accept();return;
    }
    QTreeWidget::keyPressEvent(event);
}
void NotebookTree::refreshTheme()
{
    // Note glyphs pick up the active palette when painted. Keep collapsed folders lazy.
    setMemoryLibraries(m_memoryLibraries);
    doItemsLayout();
    viewport()->update();
}
void NotebookTree::setMemoryLibraries(const QList<MemoryLibraryRecord>& values)
{
    m_memoryLibraries=values;
    const auto folderIcon = NocturneUi::icon(NocturneUi::Glyph::Folder);
    for(auto* item:m_folders){item->setIcon(0,folderIcon);item->setData(Qt::UserRole+101,false);item->setToolTip(0,item->text(0));}
    for(const auto& value:values)if(auto* item=m_folders.value(value.rootId)){
        item->setIcon(0,NocturneUi::icon(NocturneUi::Glyph::Memory,value.enabled?NocturneUi::theme().accent:NocturneUi::theme().muted));
        item->setData(Qt::UserRole+101,true);
        item->setToolTip(0,QStringLiteral("%1 · AI 记忆组 · %2").arg(value.name,value.enabled?QStringLiteral("共享中"):QStringLiteral("未共享")));
    }
    viewport()->update();
}
void NotebookTree::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
    else QTreeWidget::dragEnterEvent(event);
}
void NotebookTree::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
    else QTreeWidget::dragMoveEvent(event);
}
void NotebookTree::dropEvent(QDropEvent* event)
{
    NotebookItem* target = itemAt(event->position().toPoint());
    if (target && !event->mimeData()->hasUrls()
        && (dropIndicatorPosition() == QAbstractItemView::AboveItem || dropIndicatorPosition() == QAbstractItemView::BelowItem))
        target = static_cast<NotebookItem*>(target->parent());
    if (target && !target->isFolder()) target = static_cast<NotebookItem*>(target->parent());
    const qint64 parentId = target ? target->data(Qt::UserRole).toLongLong() : 0;
    if (event->mimeData()->hasUrls()) {
        QStringList paths;
        for (const auto& url : event->mimeData()->urls()) if (url.isLocalFile()) paths.append(url.toLocalFile());
        if (!paths.isEmpty()) { emit filesDropped(paths, parentId); event->acceptProposedAction(); }
        return;
    }
    auto* source = currentItem();
    if (event->source() == this && source) {
        emit moveRequested(source->isFolder(), source->data(Qt::UserRole).toLongLong(), parentId);
        event->setDropAction(Qt::MoveAction); event->accept();
    }
}

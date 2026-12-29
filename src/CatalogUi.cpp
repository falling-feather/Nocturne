#include "FolderComboBox.h"
#include "Branding.h"
#include "WorkspaceStore.h"
#include <algorithm>
#include <utility>
#include "MainWindow.h"
#include "MetadataStore.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"
#include "StarMapView.h"
#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QString metadataText(const EffectiveMetadata &value)
{
    return stageLabel(value.stage) + " · " + purposeLabel(value.purpose);
}
struct CatalogTarget
{
    ItemKey key;
    QString label;
};
QList<CatalogTarget> targets(Database &db)
{
    const auto folders = db.listFolders();
    const auto paths = FolderComboBox::folderPaths(folders);
    QList<CatalogTarget> result;
    for (const auto &f : folders)
        result.append(
            CatalogTarget{{ItemKind::Folder, f.id}, QStringLiteral("目录 · ") + paths.value(f.id, f.name)});
    for (const auto &n : db.listNoteSummaries())
        result.append(CatalogTarget{{ItemKind::Note, n.id},
                                    QStringLiteral("笔记 · ") +
                                        paths.value(n.folderId, QStringLiteral("未分组")) + " / " + n.title});
    return result;
}
} // namespace
void MainWindow::initializeCatalogUi()
{
    auto *nav = qobject_cast<QVBoxLayout *>(m_navigation->layout());
    auto *bar = new QWidget(m_navigation);
    bar->setObjectName("metadataFilterBar");
    bar->hide();
    auto* toggle = new QToolButton(m_navigation);
    toggle->setObjectName("catalogFilterToggle");
    toggle->setText(QStringLiteral("筛选"));
    toggle->setAccessibleName(QStringLiteral("按阶段或用途筛选"));
    toggle->setToolTip(QStringLiteral("展开或收起阶段和用途筛选"));
    toggle->setCheckable(true);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    NocturneUi::setGlyph(toggle, NocturneUi::Glyph::Filter);
    m_navigation->findChild<QHBoxLayout*>("noteViewRow")->addWidget(toggle);
    connect(toggle, &QToolButton::toggled, bar, &QWidget::setVisible);
    connect(toggle, &QToolButton::toggled, this, &MainWindow::updateAdaptiveLayout);
    auto *layout = new QVBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    auto *stageRow = new QGridLayout;
    stageRow->setSpacing(2);
    auto *buttons = new QButtonGroup(bar);
    buttons->setExclusive(true);
    int stageIndex = 0;
    auto stageButton = [&](QString text, const char *name, std::optional<WorkStage> value) {
        auto *b = new QToolButton(bar);
        b->setObjectName(name);
        b->setText(text);
        b->setCheckable(true);
        b->setChecked(!value);
        b->setToolTip(value ? stageLabel(*value) : QStringLiteral("全部阶段"));
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        buttons->addButton(b);
        stageRow->addWidget(b, stageIndex / 3, stageIndex % 3);
        ++stageIndex;
        connect(b, &QToolButton::clicked, this, [this, value] {
            m_metadataFilter.stage = value;
            refreshNotes(m_currentNoteId, NotebookTree::Refresh::Filter);
        });
    };
    stageButton(QStringLiteral("全部阶段"), "stageAll", {});
    stageButton(QStringLiteral("构思中"), "stageIdea", WorkStage::Idea);
    stageButton(QStringLiteral("推进中"), "stageInProgress", WorkStage::InProgress);
    stageButton(QStringLiteral("已完成"), "stageCompleted", WorkStage::Completed);
    stageButton(QStringLiteral("暂缓"), "stagePaused", WorkStage::Paused);
    stageButton(QStringLiteral("未设置"), "stageUnspecified", WorkStage::Unspecified);
    layout->addLayout(stageRow);
    auto *purpose = new NocturneComboBox(bar);
    purpose->setObjectName("purposeFilter");
    purpose->addItem(QStringLiteral("全部用途"), QString());
    for (auto value : materialPurposes())
        purpose->addItem(purposeLabel(value), purposeKey(value));
    purpose->setToolTip(QStringLiteral("按资料用途筛选，可与阶段、目录和文字搜索组合"));
    layout->addWidget(purpose);
    connect(purpose, &QComboBox::currentIndexChanged, this, [this, purpose] {
        m_metadataFilter.purpose = purposeFromKey(purpose->currentData().toString());
        refreshNotes(m_currentNoteId, NotebookTree::Refresh::Filter);
    });
    nav->insertWidget(nav->indexOf(m_noteList), bar);
    m_starMapButton = new QToolButton(m_navigation);
    m_starMapButton->setObjectName("starMapButton");
    NocturneUi::setGlyph(m_starMapButton, NocturneUi::Glyph::Constellation);
    m_starMapButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_starMapButton->setMinimumHeight(32);
    m_starMapButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_starMapButton->setText(QStringLiteral("星图"));
    m_starMapButton->setCheckable(true);
    m_starMapButton->setToolTip(QStringLiteral("用星图查看目录归属与手动关联"));
    m_navigation->findChild<QHBoxLayout*>("noteExtensions")->insertWidget(0, m_starMapButton, 1);
    connect(m_starMapButton, &QToolButton::clicked, this, &MainWindow::toggleStarMap);
    auto *row = m_writingColumn->findChild<QHBoxLayout*>("noteDetails");
    m_metadataButton = new QToolButton(this);
    m_metadataButton->setObjectName("itemMetadataButton");
    m_metadataButton->setText(QStringLiteral("属性"));
    NocturneUi::setGlyph(m_metadataButton, NocturneUi::Glyph::Tag);
    m_metadataButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    row->addWidget(m_metadataButton);
    connect(m_metadataButton, &QToolButton::clicked, this, [this] {
        if (m_currentNoteId > 0)
            editItemMetadata({ItemKind::Note, m_currentNoteId});
    });
}
bool MainWindow::rebuildCatalog(NotebookTree::Refresh mode, QString* error)
{
    const auto scope = m_folderFilter->currentData().toLongLong();
    const auto keyword = m_searchEdit->text().trimmed();
    auto notes = m_database->listNoteSummaries(keyword, error, scope);
    if (!error->isEmpty()) return false;
    const auto folders = m_database->listFolders(error);
    if (!error->isEmpty()) return false;
    const auto activity = WorkspaceStore(*m_database).listActivity(m_viewMode == "recent", error);
    if (!error->isEmpty()) return false;

    const MetadataResolver metadata(folders);
    if (m_metadataFilter.active())
        notes.removeIf([&](const NoteSummary& n) {
            return !m_metadataFilter.matches(metadata.resolve(n.metadata, n.folderId));
        });
    if (m_viewMode == "pinned") {
        notes.removeIf([&](const NoteSummary& n) { return !activity.contains(n.id); });
    } else if (m_viewMode == "recent") {
        notes.removeIf([&](const NoteSummary& n) { return !activity.value(n.id).openedAt.isValid(); });
        std::stable_sort(notes.begin(), notes.end(), [&](const NoteSummary& a, const NoteSummary& b) {
            return activity.value(a.id).openedAt > activity.value(b.id).openedAt;
        });
        if (notes.size() > 100) notes.resize(100);
    }

    // Include the path to each match, plus matching empty project folders.
    // The ordinary all-notes view needs no second traversal of the hierarchy.
    const bool filtering = m_metadataFilter.active() || !keyword.isEmpty();
    QSet<qint64> matchingFolders;
    if (!filtering && scope == Database::AllFolders) {
        m_catalogFolders = folders;
    } else {
        QHash<qint64, qint64> parents;
        for (const auto& f : folders) parents.insert(f.id, f.parentId);
        QSet<qint64> kept;
        auto keepPath = [&](qint64 id) {
            while (id > 0 && !kept.contains(id)) {
                kept.insert(id);
                id = parents.value(id);
            }
        };
        auto inScope = [&](qint64 id) {
            if (scope == Database::AllFolders) return true;
            QSet<qint64> seen;
            while (id > 0 && !seen.contains(id)) {
                if (id == scope) return true;
                seen.insert(id);
                id = parents.value(id);
            }
            return false;
        };
        if (m_metadataFilter.active() && keyword.isEmpty() && m_viewMode == "all") {
            for (const auto& f : folders) {
                if (inScope(f.id) && m_metadataFilter.matches(metadata.folder(f.id))) {
                    matchingFolders.insert(f.id);
                    keepPath(f.id);
                }
            }
        }
        for (const auto& note : std::as_const(notes)) keepPath(note.folderId);
        if (scope > 0) keepPath(scope);
        m_catalogFolders.clear();
        for (const auto& f : folders)
            if (kept.contains(f.id)) m_catalogFolders.append(f);
    }

    const QSignalBlocker blocker(m_noteList);
    m_noteList->rebuildFolders(folders, mode);
    for (const auto& note : std::as_const(notes))
        m_noteList->addNote(note, metadata.resolve(note.metadata, note.folderId), activity.value(note.id).pinned);
    m_noteList->finishRebuild(filtering, matchingFolders);
    m_noteList->setMemoryLibraries(MemoryLibraryStore(*m_database).libraries());

    QStringList filters;
    if (m_metadataFilter.stage) filters << stageLabel(*m_metadataFilter.stage);
    if (m_metadataFilter.purpose) filters << purposeLabel(*m_metadataFilter.purpose);
    auto* toggle = m_navigation->findChild<QToolButton*>("catalogFilterToggle");
    toggle->setText(filters.isEmpty() ? QStringLiteral("筛选") : QStringLiteral("筛选 %1").arg(filters.size()));
    m_noteCountLabel->setVisible(!filters.isEmpty());
    m_noteCountLabel->setText(QStringLiteral("筛选 · ") + filters.join(" / "));
    m_navigation->findChild<QLabel*>("libraryCount")->setText(QString::number(notes.size()));
    return true;
}

void MainWindow::updateMetadataButton()
{
    if (!m_metadataButton)
        return;
    m_metadataButton->setEnabled(m_currentNoteId > 0);
    if (m_currentNoteId <= 0)
    {
        m_metadataButton->setText(QStringLiteral("属性"));
        return;
    }
    const auto value = m_noteList->effectiveMetadata(m_currentNoteId);
    m_metadataButton->setText(value.stage == WorkStage::Unspecified &&
                                      value.purpose == MaterialPurpose::Unspecified
                                  ? QStringLiteral("属性")
                                  : QStringLiteral("属性 · ") + (value.stage != WorkStage::Unspecified
                                                                     ? stageLabel(value.stage)
                                                                     : purposeLabel(value.purpose)));
    m_metadataButton->setToolTip(
        metadataText(value) + "\n" +
        (value.stageFolder > 0 ? QStringLiteral("阶段继承自：") + m_noteList->folderPath(value.stageFolder)
                               : QStringLiteral("阶段：本篇设置／未设置")) +
        "\n" +
        (value.purposeFolder > 0 ? QStringLiteral("用途继承自：") + m_noteList->folderPath(value.purposeFolder)
                                 : QStringLiteral("用途：本篇设置／未设置")) +
        QStringLiteral("\n点击编辑属性"));
}
void MainWindow::editItemMetadata(ItemKey key)
{
    if (!saveCurrentNote())
        return;
    MetadataStore store(*m_database);
    if (!store.exists(key))
        return;
    QString title;
    for (const auto &item : targets(*m_database))
        if (item.key == key)
        {
            title = item.label;
            break;
        }
    const auto value = store.attributes(key);
    NocturneDialog dialog(this);
    dialog.setObjectName("itemMetadataDialog");
    dialog.setWindowTitle(QStringLiteral("属性与分类"));
    dialog.resize(460, 300);
    auto *layout = new QVBoxLayout(dialog.body());
    auto *heading = new QLabel(title, dialog.body());
    heading->setTextFormat(Qt::PlainText);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto *form = new QFormLayout;
    auto *stage = new NocturneComboBox(dialog.body());
    stage->setObjectName("itemStageCombo");
    stage->addItem(QStringLiteral("继承上级"), "inherit");
    for (auto v : workStages())
        stage->addItem(stageLabel(v), stageKey(v));
    stage->setCurrentIndex(stage->findData(value.stage ? stageKey(*value.stage) : "inherit"));
    form->addRow(QStringLiteral("阶段"), stage);
    auto *purpose = new NocturneComboBox(dialog.body());
    purpose->setObjectName("itemPurposeCombo");
    purpose->addItem(QStringLiteral("继承上级"), "inherit");
    for (auto v : materialPurposes())
        purpose->addItem(purposeLabel(v), purposeKey(v));
    purpose->setCurrentIndex(purpose->findData(value.purpose ? purposeKey(*value.purpose) : "inherit"));
    form->addRow(QStringLiteral("用途"), purpose);
    layout->addLayout(form);
    auto *hint = new QLabel(
        QStringLiteral(
            "“继承上级”跟随项目组；“未设置／未分类”只清除此项的继承。保存后，目录筛选与星图会一起更新。"),
        dialog.body());
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *status = new QLabel(dialog.body());
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *controls = new QHBoxLayout;
    auto *links = new QPushButton(QStringLiteral("关联资料…"), dialog.body());
    links->setObjectName("metadataRelationsButton");
    controls->addWidget(links);
    controls->addStretch();
    auto *cancel = new QPushButton(QStringLiteral("取消"), dialog.body());
    controls->addWidget(cancel);
    auto *save = new QPushButton(QStringLiteral("保存属性"), dialog.body());
    save->setObjectName("saveItemMetadataButton");
    controls->addWidget(save);
    layout->addLayout(controls);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(links, &QPushButton::clicked, this, [this, key] { editItemRelations(key); });
    connect(save, &QPushButton::clicked, &dialog, [&] {
        QString error;
        ItemMetadata next{stageFromKey(stage->currentData().toString()),
                          purposeFromKey(purpose->currentData().toString())};
        if (!store.setAttributes(key, next, &error))
        {
            status->setText(error);
            return;
        }
        dialog.accept();
    });
    if (dialog.exec() == QDialog::Accepted)
    {
        refreshNotes(m_currentNoteId, NotebookTree::Refresh::Preserve);
    }
}
void MainWindow::editItemRelations(ItemKey key)
{
    if (!saveCurrentNote())
        return;
    MetadataStore store(*m_database);
    if (!store.exists(key))
        return;
    const auto all = targets(*m_database);
    QHash<ItemKey, QString> labels;
    for (const auto &target : all)
        labels.insert(target.key, target.label);
    NocturneDialog dialog(this);
    dialog.setObjectName("itemRelationsDialog");
    dialog.setWindowTitle(QStringLiteral("关联资料"));
    dialog.resize(620, 560);
    auto *layout = new QVBoxLayout(dialog.body());
    auto *heading = new QLabel(labels.value(key), dialog.body());
    heading->setTextFormat(Qt::PlainText);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto *search = new QLineEdit(dialog.body());
    search->setObjectName("relationSearch");
    search->setPlaceholderText(QStringLiteral("查找要关联的笔记或项目…"));
    layout->addWidget(search);
    auto *candidates = new QListWidget(dialog.body());
    candidates->setObjectName("relationCandidates");
    layout->addWidget(candidates, 1);
    auto *add = new QPushButton(QStringLiteral("添加关联"), dialog.body());
    add->setObjectName("addRelationButton");
    layout->addWidget(add);
    layout->addWidget(new QLabel(QStringLiteral("已有的双向关联"), dialog.body()));
    auto *linked = new QListWidget(dialog.body());
    linked->setObjectName("existingRelations");
    layout->addWidget(linked, 1);
    auto *status = new QLabel(dialog.body());
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *row = new QHBoxLayout;
    auto *remove = new QPushButton(QStringLiteral("移除选中关联"), dialog.body());
    remove->setObjectName("removeRelationButton");
    auto *close = new QPushButton(QStringLiteral("完成"), dialog.body());
    close->setObjectName("closeRelationsButton");
    row->addWidget(remove);
    row->addStretch();
    row->addWidget(close);
    layout->addLayout(row);
    auto refresh = [&] {
        QSet<ItemKey> existing;
        linked->clear();
        for (const auto &relation : store.relations())
            if (relation.from == key || relation.to == key)
            {
                const auto target = relation.from == key ? relation.to : relation.from;
                existing.insert(target);
                auto *item = new QListWidgetItem(labels.value(target), linked);
                item->setData(Qt::UserRole, QVariant::fromValue(target));
            }
        candidates->clear();
        for (const auto &target : all)
            if (!(target.key == key) && !existing.contains(target.key) &&
                target.label.contains(search->text(), Qt::CaseInsensitive))
            {
                auto *item = new QListWidgetItem(target.label, candidates);
                item->setData(Qt::UserRole, QVariant::fromValue(target.key));
            }
        add->setEnabled(candidates->count() > 0);
        remove->setEnabled(linked->count() > 0);
    };
    connect(search, &QLineEdit::textChanged, &dialog, [&] { refresh(); });
    connect(add, &QPushButton::clicked, &dialog, [&] {
        if (!candidates->currentItem())
            return;
        QString error;
        if (!store.setRelation(key, candidates->currentItem()->data(Qt::UserRole).value<ItemKey>(), true,
                               &error))
            status->setText(error);
        refresh();
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (!linked->currentItem())
            return;
        QString error;
        if (!store.setRelation(key, linked->currentItem()->data(Qt::UserRole).value<ItemKey>(), false,
                               &error))
            status->setText(error);
        refresh();
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    refresh();
    dialog.exec();
    refreshNotes(m_currentNoteId, NotebookTree::Refresh::Preserve);
}
void MainWindow::toggleStarMap()
{
    if (!showNotes() || !saveCurrentNote())
    {
        QSignalBlocker b(m_starMapButton);
        m_starMapButton->setChecked(m_graphActive);
        return;
    }
    if (m_graphActive)
    {
        leaveStarMap();
        refreshNotes(m_currentNoteId, NotebookTree::Refresh::Preserve);
        if (m_indexRefreshTimer)
            m_indexRefreshTimer->start();
        return;
    }
    if (!m_starMap)
    {
        m_starMap = new StarMapView(m_catalogStack);
        m_catalogStack->addWidget(m_starMap);
        connect(m_starMap, &StarMapView::openRequested, this, &MainWindow::openCatalogItem);
        connect(m_starMap, &StarMapView::attributesRequested, this, &MainWindow::editItemMetadata);
        connect(m_starMap, &StarMapView::relationsRequested, this, &MainWindow::editItemRelations);
        connect(m_starMap, &StarMapView::notesVisibilityChanged, this, &MainWindow::refreshStarMap);
        connect(m_starMap, &StarMapView::scopeClearRequested, this, [this] { m_folderFilter->setCurrentIndex(0); });
        connect(m_starMap, &StarMapView::sceneRequested, this, &MainWindow::refreshStarMap);
    }
    m_graphActive = true;
    suspendHeavyContent();
    m_starMapButton->setChecked(true);
    m_starMapButton->setText(QStringLiteral("返回笔记"));
    m_catalogStack->setCurrentWidget(m_starMap);
    if (m_indexRefreshTimer)
        m_indexRefreshTimer->start();
    updateAdaptiveLayout();
    refreshStarMap();
}
void MainWindow::refreshStarMap()
{
    if (!m_graphActive || !m_starMap || !m_starMap->isVisible() || !isVisible() || isMinimized())
        return;
    QString error;
    const auto relations = MetadataStore(*m_database).relations(&error);
    if (!error.isEmpty())
    {
        setStatusMessage(error, true);
        return;
    }
    m_starMap->setScoped(m_folderFilter->currentIndex() > 0);
    m_starMap->setCatalog(m_catalogFolders, m_noteList->summaries(), relations, m_folderFilter->currentText());
}
void MainWindow::leaveStarMap()
{
    m_graphActive = false;
    if (m_starMapButton)
    {
        m_starMapButton->setChecked(false);
        m_starMapButton->setText(QStringLiteral("星图"));
    }
    m_catalogStack->setCurrentIndex(0);
    if (m_starMap)
        m_starMap->releaseScene();
    updateAdaptiveLayout();
}
void MainWindow::clearCatalogFilters()
{
    m_metadataFilter = {};
    m_viewMode = "all";
    if (auto *stage = findChild<QToolButton *>("stageAll"))
        stage->setChecked(true);
    if (auto *purpose = findChild<QComboBox *>("purposeFilter"))
    {
        QSignalBlocker b(purpose);
        purpose->setCurrentIndex(0);
    }
    for (const auto &mode : {"all", "recent", "pinned"})
        if (auto *button = findChild<QToolButton *>(QString("noteView_") + mode))
            button->setChecked(QString(mode) == "all");
}
void MainWindow::openCatalogItem(ItemKey key)
{
    if (key.kind == ItemKind::Folder)
    {
        const int index = m_folderFilter->findData(key.id);
        if (index >= 0)
            m_folderFilter->setCurrentIndex(index);
        return;
    }
    openNoteById(key.id);
}

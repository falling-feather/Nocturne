#include "StyleLibraryView.h"
#include "AiExchange.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "StylePreview.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHideEvent>
#include <QImageReader>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

class StylePoster final : public QLabel
{
public:
    using QLabel::QLabel;
    void setImage(const QPixmap& image)
    {
        m_original = image;
        clear();
        fit();
    }
protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        fit();
    }
private:
    void fit()
    {
        if (!m_original.isNull())
            setPixmap(m_original.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    QPixmap m_original;
};

StyleLibraryView::StyleLibraryView(Database& database, const QString& library, QWidget* parent)
    : QWidget(parent), m_store(database), m_library(library), m_dataDirectory(database.dataDirectory())
{
    using namespace NocturneUi;
    setObjectName("styleLibraryWorkspace");
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    m_navigation = new NocturneGlassPanel(false, this);
    m_navigation->setObjectName("styleNavigation");
    m_navigation->setFixedWidth(280);
    auto* nav = new QVBoxLayout(m_navigation);
    nav->setContentsMargins(16, 20, 16, 20);
    nav->setSpacing(14);
    auto* back = new QPushButton(QStringLiteral("返回笔记"), m_navigation);
    back->setObjectName("returnToNotesButton");
    setGlyph(back, Glyph::ArrowLeft);
    nav->addWidget(back);
    connect(back, &QPushButton::clicked, this, &StyleLibraryView::notesRequested);
    auto* caption = new QHBoxLayout;
    auto* label = new QLabel(QStringLiteral("网页资料库"));
    label->setObjectName("sectionCaption");
    caption->addWidget(label);
    m_count = new QLabel;
    m_count->setObjectName("libraryCount");
    caption->addWidget(m_count);
    caption->addStretch();
    nav->addLayout(caption);
    auto* add = new QPushButton(QStringLiteral("  对接项目目录"));
    add->setObjectName("addStyleProject");
    add->setProperty("primaryAction", true);
    add->setProperty("iconTone", QStringLiteral("primary"));
    add->setMinimumHeight(40);
    setGlyph(add, Glyph::Plus);
    nav->addWidget(add);
    connect(add, &QPushButton::clicked, this, &StyleLibraryView::addProject);
    m_search = new QLineEdit;
    m_search->setObjectName("styleProjectSearch");
    m_search->setPlaceholderText(QStringLiteral("搜索项目与说明…"));
    m_search->setAccessibleName(QStringLiteral("搜索网页项目"));
    m_search->addAction(icon(Glyph::Search), QLineEdit::LeadingPosition);
    m_search->setClearButtonEnabled(true);
    nav->addWidget(m_search);
    auto* filterRow = new QHBoxLayout;
    m_filter = new QComboBox;
    m_filter->setObjectName("styleProjectFilter");
    m_filter->setAccessibleName(QStringLiteral("按前端阶段筛选项目"));
    m_filter->addItem(QStringLiteral("全部项目"), QString());
    for (auto stage : { FrontendStage::Reference, FrontendStage::InProgress, FrontendStage::Ready })
        m_filter->addItem(frontendStageName(stage), frontendStageKey(stage));
    filterRow->addWidget(m_filter, 1);
    auto* refresh = new QToolButton;
    refresh->setObjectName("refreshStyleProjects");
    refresh->setText(QStringLiteral("刷新"));
    filterRow->addWidget(refresh);
    nav->addLayout(filterRow);
    m_projects = new QListWidget;
    m_projects->setObjectName("styleProjects");
    m_projects->setAccessibleName(QStringLiteral("网页资料库项目列表"));
    m_projects->setWordWrap(true);
    m_projects->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_projects->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    nav->addWidget(m_projects, 1);
    auto* note = new QLabel(QStringLiteral("源文件保留原位\n按项目收藏界面、网页与素材。"));
    note->setWordWrap(true);
    note->setObjectName("mutedLabel");
    nav->addWidget(note);
    row->addWidget(m_navigation);

    auto* body = new NocturnePaperPanel(this);
    body->setObjectName("styleLibraryBody");
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* header = new QFrame;
    header->setObjectName("styleWorkspaceHeader");
    auto* headerRow = new QHBoxLayout(header);
    headerRow->setContentsMargins(22, 12, 22, 12);
    m_heading = new QLabel(QStringLiteral("网页资料库"));
    m_heading->setObjectName("styleWorkspaceHeading");
    m_heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerRow->addWidget(m_heading, 1);
    m_stageLabel = new QLabel;
    m_stageLabel->setObjectName("styleStageBadge");
    headerRow->addWidget(m_stageLabel);
    m_shared = new QCheckBox(QStringLiteral("Codex 共享"));
    m_shared->setObjectName("styleLibraryShared");
    m_shared->setToolTip(QStringLiteral("读取此库，并按你的指令登记项目与素材；保留源文件，与文档资料库分别授权"));
    headerRow->addWidget(m_shared);
    auto* config = new QToolButton;
    config->setText(QStringLiteral("MCP 配置"));
    headerRow->addWidget(config);
    connect(config, &QToolButton::clicked, this, &StyleLibraryView::copyConfiguration);
    layout->addWidget(header);
    m_content = new QStackedWidget;
    m_empty = new QLabel(QStringLiteral("让喜欢的界面，有处可寻。\n\n从左侧对接一个项目目录，收藏网页与素材。"));
    m_empty->setObjectName("styleLibraryEmpty");
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_content->addWidget(m_empty);
    m_tabs = new QTabWidget;
    m_tabs->setObjectName("styleTabs");
    m_content->addWidget(m_tabs);
    layout->addWidget(m_content, 1);
    row->addWidget(body, 1);

    auto* page = new QWidget;
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(18, 14, 18, 14);
    auto* previewRow = new QHBoxLayout;
    m_play = new QPushButton(QStringLiteral("重新加载"));
    m_play->setObjectName("startStylePreview");
    previewRow->addWidget(m_play);
    auto* stop = new QPushButton(QStringLiteral("停止预览"));
    stop->setObjectName("stopStylePreview");
    previewRow->addWidget(stop);
    auto* snapshot = new QPushButton(QStringLiteral("更新缩略图"));
    snapshot->setObjectName("captureStylePreview");
    previewRow->addWidget(snapshot);
    previewRow->addStretch();
    pageLayout->addLayout(previewRow);
    m_previewStatus = new QLabel;
    m_previewStatus->setObjectName("stylePreviewStatus");
    m_previewStatus->setWordWrap(true);
    pageLayout->addWidget(m_previewStatus);
    m_previewStack = new QStackedWidget;
    auto* placeholder = new QLabel(QStringLiteral("网页预览已暂停\n\n点击“重新加载”继续查看。"));
    placeholder->setObjectName("stylePreviewPlaceholder");
    placeholder->setWordWrap(true);
    placeholder->setAlignment(Qt::AlignCenter);
    m_previewStack->addWidget(placeholder);
    m_web = new StylePreview;
    m_previewStack->addWidget(m_web);
    pageLayout->addWidget(m_previewStack, 1);
    m_tabs->addTab(page, QStringLiteral("网页预览"));
    connect(m_play, &QPushButton::clicked, this, [this] {
        suspendPreview();
        m_paused = false;
        startPreview();
    });
    connect(stop, &QPushButton::clicked, this, [this] {
        m_paused = true;
        suspendPreview();
        m_previewStatus->setText(QStringLiteral("预览已停止，浏览器资源将回收。"));
    });
    connect(snapshot, &QPushButton::clicked, m_web, &StylePreview::capture);
    connect(m_web, &StylePreview::loaded, this, [this] {
        m_previewStatus->setText(QStringLiteral("本地网页已就绪 · 仅加载项目目录内的资源"));
    });
    connect(m_web, &StylePreview::failed, this, [this](const QString& error) {
        m_previewStatus->setText(error);
        m_previewStack->setCurrentIndex(0);
        m_previewProject.clear();
    });
    connect(m_web, &StylePreview::snapshotSaved, this, [this](const QString&) {
        m_previewStatus->setText(QStringLiteral("网页缩略图已更新。"));
    });

    auto* assetPage = new QWidget;
    auto* assetLayout = new QVBoxLayout(assetPage);
    assetLayout->setContentsMargins(18, 14, 18, 14);
    auto* assetRow = new QHBoxLayout;
    auto* addImage = new QPushButton(QStringLiteral("＋ 登记图片素材"));
    addImage->setObjectName("addStyleAsset");
    assetRow->addWidget(addImage);
    auto* removeImage = new QPushButton(QStringLiteral("移除素材关联"));
    removeImage->setObjectName("removeStyleAsset");
    assetRow->addWidget(removeImage);
    assetRow->addStretch();
    assetLayout->addLayout(assetRow);
    auto* assetSplit = new QSplitter;
    m_assets = new QListWidget(assetSplit);
    m_assets->setObjectName("styleAssets");
    m_assets->setAccessibleName(QStringLiteral("项目素材"));
    m_assets->setViewMode(QListView::IconMode);
    m_assets->setIconSize(QSize(144, 100));
    m_assets->setGridSize(QSize(176, 156));
    m_assets->setMinimumWidth(194);
    m_assets->setMaximumWidth(370);
    m_assets->setResizeMode(QListView::Adjust);
    m_assets->setMovement(QListView::Static);
    m_assets->setWordWrap(true);
    auto* imagePage = new QWidget(assetSplit);
    auto* imageLayout = new QVBoxLayout(imagePage);
    m_assetImage = new StylePoster;
    m_assetImage->setObjectName("styleAssetImage");
    m_assetImage->setMinimumSize(160, 200);
    m_assetImage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    m_assetImage->setAlignment(Qt::AlignCenter);
    imageLayout->addWidget(m_assetImage, 1);
    m_assetDetails = new QLabel;
    m_assetDetails->setObjectName("styleAssetDetails");
    m_assetDetails->setWordWrap(true);
    m_assetDetails->setTextInteractionFlags(Qt::TextSelectableByMouse);
    imageLayout->addWidget(m_assetDetails);
    assetSplit->setStretchFactor(1, 1);
    assetLayout->addWidget(assetSplit, 1);
    m_tabs->addTab(assetPage, QStringLiteral("素材"));
    connect(addImage, &QPushButton::clicked, this, &StyleLibraryView::addAsset);
    connect(removeImage, &QPushButton::clicked, this, [this] {
        if (!m_assets->currentItem()) return;
        QString error;
        if (!m_store.removeAsset(m_library, m_assets->currentItem()->data(Qt::UserRole).toString(), &error))
            m_message->setText(error);
        refreshAssets();
    });
    connect(m_assets, &QListWidget::currentRowChanged, this, &StyleLibraryView::showAsset);
    connect(m_assets, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!m_current || !item) return;
        for (const auto& asset : m_currentAssets) {
            if (asset.id != item->data(Qt::UserRole).toString() || asset.kind != "source") continue;
            if (m_sourceFiles->findText(asset.path) < 0) m_sourceFiles->addItem(asset.path);
            m_sourceFiles->setCurrentText(asset.path);
            readSource();
            m_tabs->setCurrentIndex(Source);
            return;
        }
    });

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* overview = new QWidget;
    overview->setObjectName("styleOverview");
    auto* info = new QVBoxLayout(overview);
    info->setContentsMargins(28, 24, 28, 24);
    info->setSpacing(18);
    m_status = new QLabel;
    m_status->setObjectName("styleProjectStatus");
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->addWidget(m_status);
    auto* form = new QFormLayout;
    form->setSpacing(14);
    m_title = new QLineEdit;
    m_title->setObjectName("styleProjectTitle");
    m_title->setMaxLength(160);
    form->addRow(QStringLiteral("项目名称"), m_title);
    m_stage = new QComboBox;
    m_stage->setObjectName("styleProjectStage");
    for (auto stage : { FrontendStage::Reference, FrontendStage::InProgress, FrontendStage::Ready })
        m_stage->addItem(frontendStageName(stage), frontendStageKey(stage));
    form->addRow(QStringLiteral("前端阶段"), m_stage);
    auto* entryRow = new QHBoxLayout;
    m_entry = new QLineEdit;
    m_entry->setObjectName("styleProjectEntry");
    m_entry->setReadOnly(true);
    m_entry->setPlaceholderText(QStringLiteral("可留空，作为素材项目"));
    entryRow->addWidget(m_entry, 1);
    auto* choose = new QPushButton(QStringLiteral("选择 HTML…"));
    entryRow->addWidget(choose);
    form->addRow(QStringLiteral("网页入口"), entryRow);
    connect(choose, &QPushButton::clicked, this, &StyleLibraryView::chooseEntry);
    m_description = new QPlainTextEdit;
    m_description->setObjectName("styleProjectDescription");
    m_description->setMinimumHeight(160);
    m_description->setPlaceholderText(QStringLiteral("记录用途、设计特点、来源及可复用的部分。"));
    form->addRow(QStringLiteral("项目说明"), m_description);
    info->addLayout(form);
    auto* hint = new QLabel(QStringLiteral("“已完善前端”表示本次确认的布局与交互；源文件变化后需要重新复核。"));
    hint->setWordWrap(true);
    hint->setObjectName("mutedLabel");
    info->addWidget(hint);
    auto* saveRow = new QHBoxLayout;
    m_save = new QPushButton(QStringLiteral("保存并确认阶段"));
    m_save->setObjectName("saveStyleProject");
    m_save->setProperty("primaryAction", true);
    saveRow->addWidget(m_save);
    m_discard = new QPushButton(QStringLiteral("撤销修改"));
    m_discard->setObjectName("discardStyleProject");
    saveRow->addWidget(m_discard);
    saveRow->addStretch();
    info->addLayout(saveRow);
    auto* fileRow = new QHBoxLayout;
    auto* folder = new QPushButton(QStringLiteral("打开文件夹"));
    folder->setObjectName("openStyleProjectFolder");
    fileRow->addWidget(folder);
    auto* copyPath = new QPushButton(QStringLiteral("复制完整路径"));
    copyPath->setObjectName("copyStyleProjectPath");
    fileRow->addWidget(copyPath);
    connect(copyPath,&QPushButton::clicked,this,[this] {
        if (!m_current) return;
        QApplication::clipboard()->setText(QDir::toNativeSeparators(m_current->root));
        m_message->setText(QStringLiteral("已复制当前文件夹的完整路径。"));
    });
    m_preserve = new QPushButton(QStringLiteral("保存副本到夜航…"));
    m_preserve->setObjectName("preserveStyleProject");
    fileRow->addWidget(m_preserve);
    connect(m_preserve, &QPushButton::clicked, this, &StyleLibraryView::preserveProject);
    auto* remove = new QPushButton(QStringLiteral("移除关联"));
    remove->setObjectName("removeStyleProject");
    fileRow->addWidget(remove);
    fileRow->addStretch();
    info->addLayout(fileRow);
    info->addStretch();
    scroll->setWidget(overview);
    m_tabs->addTab(scroll, QStringLiteral("项目信息"));
    connect(m_save, &QPushButton::clicked, this, &StyleLibraryView::saveProject);
    connect(m_discard, &QPushButton::clicked, this, [this] {
        if (m_current) loadProject(m_current->id, true);
    });
    connect(folder, &QPushButton::clicked, this, [this] {
        if (m_current) QDesktopServices::openUrl(QUrl::fromLocalFile(m_current->root));
    });
    connect(remove, &QPushButton::clicked, this, &StyleLibraryView::removeProject);

    auto* sourcePage = new QWidget;
    auto* sourceLayout = new QVBoxLayout(sourcePage);
    sourceLayout->setContentsMargins(18, 14, 18, 14);
    auto* sourceRow = new QHBoxLayout;
    m_sourceFiles = new QComboBox;
    m_sourceFiles->setObjectName("styleSourceFiles");
    sourceRow->addWidget(m_sourceFiles, 1);
    auto* chooseFile = new QPushButton(QStringLiteral("选择源码文件"));
    sourceRow->addWidget(chooseFile);
    sourceLayout->addLayout(sourceRow);
    m_code = new QPlainTextEdit;
    m_code->setObjectName("styleSourceCode");
    m_code->setReadOnly(true);
    m_code->setFont(QFont(QStringLiteral("Consolas"), 11));
    sourceLayout->addWidget(m_code, 1);
    m_tabs->addTab(sourcePage, QStringLiteral("源码"));
    connect(m_sourceFiles, &QComboBox::currentTextChanged, this, &StyleLibraryView::readSource);
    connect(chooseFile, &QPushButton::clicked, this, &StyleLibraryView::chooseSource);
    m_message = new QLabel;
    m_message->setObjectName("styleLibraryMessage");
    m_message->setWordWrap(true);
    m_message->setContentsMargins(22, 8, 22, 8);
    layout->addWidget(m_message);

    connect(m_projects, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item) selectProject(item->data(Qt::UserRole).toString());
    });
    connect(m_search, &QLineEdit::textChanged, this, [this] { refreshProjects({}, false); });
    connect(m_filter, &QComboBox::currentIndexChanged, this, [this] { refreshProjects({}, false); });
    connect(refresh, &QToolButton::clicked, this, [this] {
        if (prepareToLeave()) reload();
    });
    connect(m_shared, &QCheckBox::toggled, this, [this](bool on) {
        QString error;
        if (!m_store.setEnabled(m_library, on, &error)) {
            const QSignalBlocker blocker(m_shared);
            m_shared->setChecked(!on);
            m_message->setText(error);
        }
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (m_loading) return;
        if (index == Web) {
            m_paused = false;
            startPreview();
        } else suspendPreview();
        if (index == Assets) showAsset();
        else m_assetImage->setImage({});
    });
    m_updates = new QTimer(this);
    m_updates->setInterval(1000);
    connect(m_updates, &QTimer::timeout, this, &StyleLibraryView::refreshExternalChanges);
}

StyleLibraryView::~StyleLibraryView()
{
    m_updates->stop();
    disconnect(m_web, nullptr, this, nullptr);
    m_web->stop();
}

void StyleLibraryView::setNavigationWidth(int width) { m_navigation->setFixedWidth(width); }
void StyleLibraryView::setNavigationVisible(bool visible) { m_navigation->setVisible(visible); }

void StyleLibraryView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    m_dataVersion = m_store.dataVersion();
    m_updates->start();
    refreshAssets();
    startPreview();
}

void StyleLibraryView::hideEvent(QHideEvent* event)
{
    suspendPreview();
    m_updates->stop();
    m_assetImage->setImage({});
    for (int row = 0; row < m_assets->count(); ++row) m_assets->item(row)->setIcon({});
    QWidget::hideEvent(event);
}

void StyleLibraryView::reload()
{
    m_dataVersion = m_store.dataVersion();
    const QSignalBlocker blocker(m_shared);
    m_shared->setChecked(m_store.enabled(m_library));
    refreshProjects(m_current ? m_current->id : QString());
}

void StyleLibraryView::refreshExternalChanges()
{
    QString error;
    const auto version = m_store.dataVersion(&error);
    if (version < 0) {
        m_message->setText(error.isEmpty() ? QStringLiteral("无法检查资料库更新。") : error);
        return;
    }
    if (version == m_dataVersion) return;
    m_dataVersion = version;
    {
        const QSignalBlocker blocker(m_shared);
        m_shared->setChecked(m_store.enabled(m_library));
    }
    refreshProjects({}, false);
    refreshAssets();
}

void StyleLibraryView::refreshProjects(const QString& preferred, bool reloadCurrent)
{
    const auto keep = preferred.isEmpty() && m_current ? m_current->id : preferred;
    const QSignalBlocker blocker(m_projects);
    m_projects->clear();
    QString error;
    const auto projects = m_store.projects(m_library, m_search->text(), &error);
    int selected = -1;
    for (const auto& project : projects) {
        if (!m_filter->currentData().toString().isEmpty()
            && m_filter->currentData().toString() != frontendStageKey(project.stage)) continue;
        auto* item = new QListWidgetItem(project.name + "\n" + frontendStageName(project.stage)
            + (project.stale ? QStringLiteral(" · 待复核") : QString()), m_projects);
        item->setData(Qt::UserRole, project.id);
        item->setToolTip(locationLabel(project));
        item->setSizeHint(QSize(200, 68));
        if (project.id == keep) selected = m_projects->count() - 1;
    }
    m_count->setText(QString::number(m_projects->count()));
    // Filtering leaves the open project and any pending edits intact.
    if (!m_current && selected < 0 && m_projects->count()) selected = 0;
    m_projects->setCurrentRow(selected);
    if (reloadCurrent || !m_current) {
        QString id = selected >= 0 ? m_projects->item(selected)->data(Qt::UserRole).toString() : keep;
        if (!id.isEmpty() && !m_store.project(m_library, id)) id.clear();
        if (id.isEmpty() && m_projects->count()) {
            m_projects->setCurrentRow(0);
            id = m_projects->item(0)->data(Qt::UserRole).toString();
        }
        loadProject(id, m_current && m_current->id == id);
    }
    if (!error.isEmpty()) m_message->setText(error);
}

void StyleLibraryView::selectProject(const QString& id)
{
    if (m_loading || (m_current && m_current->id == id)) return;
    if (!prepareToLeave()) {
        const QSignalBlocker blocker(m_projects);
        for (int i = 0; i < m_projects->count(); ++i)
            if (m_current && m_projects->item(i)->data(Qt::UserRole).toString() == m_current->id)
                m_projects->setCurrentRow(i);
        return;
    }
    loadProject(id);
    const QSignalBlocker blocker(m_projects);
    for (int row = 0; row < m_projects->count(); ++row)
        if (m_projects->item(row)->data(Qt::UserRole).toString() == id) m_projects->setCurrentRow(row);
}

void StyleLibraryView::loadProject(const QString& id, bool keepTab)
{
    suspendPreview();
    m_loading = true;
    m_current = m_store.project(m_library, id);
    m_message->clear();
    m_content->setCurrentIndex(m_current ? 1 : 0);
    if (!m_current) {
        m_heading->setText(QStringLiteral("网页资料库"));
        m_stageLabel->clear();
        m_currentAssets.clear();
        m_title->clear();
        m_entry->clear();
        m_description->clear();
        m_sourceFiles->clear();
        m_assets->clear();
        m_assetImage->setImage({});
        m_assetDetails->clear();
        m_code->clear();
        m_loading = false;
        return;
    }
    const auto& project = *m_current;
    m_heading->setText(QStringLiteral("网页资料库 / ") + project.name);
    m_heading->setToolTip(project.name);
    m_stageLabel->setText(frontendStageName(project.stage)
        + (project.stale ? QStringLiteral(" · 待复核") : QString()));
    m_title->setText(project.name);
    m_entry->setText(project.entry);
    m_description->setPlainText(project.description);
    m_stage->setCurrentIndex(m_stage->findData(frontendStageKey(project.stage)));
    m_preserve->setEnabled(project.storage == StorageMode::Linked);
    m_status->setText((project.storage == StorageMode::Managed ? QStringLiteral("保存到夜航 · 随资料备份\n资料位置：")
                                                            : QStringLiteral("关联原目录 · 请保留源文件\n当前文件夹："))
        + locationLabel(project) + (project.originalRoot.isEmpty() ? QString() : QStringLiteral("\n最初来源：") + QDir::toNativeSeparators(project.originalRoot))
        + "\n" + QStringLiteral("最后更新：")
        + QDateTime::fromString(project.updatedAt, Qt::ISODateWithMs).toLocalTime().toString("yyyy-MM-dd HH:mm"));
    refreshAssets();
    m_sourceFiles->clear();
    for (const auto& path : QStringList{project.entry, "style.css", "app.js", "image-prompts.json"})
        if (!path.isEmpty() && !StyleLibraryStore::resolve(project.root, path).isEmpty())
            m_sourceFiles->addItem(path);
    readSource();
    m_play->setEnabled(!project.entry.isEmpty());
    if (!keepTab) m_tabs->setCurrentIndex(project.entry.isEmpty() ? Assets : Web);
    m_paused = false;
    m_loading = false;
    showAsset();
    startPreview();
}

QString StyleLibraryView::locationLabel(const StyleProject& project) const
{
    if (project.storage==StorageMode::Linked) return QDir::toNativeSeparators(project.root);
    return QFileInfo(QDir::cleanPath(m_dataDirectory)).fileName()
        + QStringLiteral(" → 网页资料 → ") + project.name;
}

bool StyleLibraryView::hasEdits() const
{
    return m_current && (m_title->text() != m_current->name || m_entry->text() != m_current->entry
        || m_description->toPlainText() != m_current->description
        || m_stage->currentData().toString() != frontendStageKey(m_current->stage));
}

bool StyleLibraryView::prepareToLeave()
{
    if (!hasEdits()) return true;
    const auto answer = NocturneDialogs::question(this, QStringLiteral("未保存的项目修改"),
        QStringLiteral("是否保存当前项目的说明与阶段？\n选择“暂不”会放弃尚未保存的修改。"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer == QMessageBox::Yes) return saveProject();
    if (answer == QMessageBox::No) {
        loadProject(m_current->id, true);
        return true;
    }
    return false;
}

bool StyleLibraryView::saveProject()
{
    if (!m_current) return true;
    auto project = *m_current;
    project.name = m_title->text();
    project.entry = m_entry->text();
    project.description = m_description->toPlainText();
    project.stage = *frontendStage(m_stage->currentData().toString());
    QString error;
    if (!m_store.updateProject(project, &error)) {
        m_message->setText(error);
        m_tabs->setCurrentIndex(Overview);
        return false;
    }
    refreshProjects(project.id);
    m_message->setText(QStringLiteral("项目说明与前端阶段已保存。"));
    return true;
}

bool StyleLibraryView::flushPendingEdits() { return !hasEdits() || saveProject(); }

void StyleLibraryView::refreshAssets()
{
    const auto selected = m_assets->currentItem() ? m_assets->currentItem()->data(Qt::UserRole).toString() : QString();
    m_currentAssets = m_current ? m_store.assets(m_library, m_current->id) : QList<StyleAsset>();
    const QSignalBlocker blocker(m_assets);
    m_assets->clear();
    int row = 0;
    for (const auto& asset : m_currentAssets) {
        QIcon thumbnail;
        if (asset.kind == "source") thumbnail = NocturneUi::icon(NocturneUi::Glyph::Book);
        else {
            QImageReader reader(StyleLibraryStore::resolve(m_current->root, asset.path));
            if (reader.size().isValid()) reader.setScaledSize(reader.size().scaled(144, 100, Qt::KeepAspectRatio));
            thumbnail = QIcon(QPixmap::fromImage(reader.read()));
        }
        auto* item = new QListWidgetItem(thumbnail, asset.name + "\n"
            + (asset.kind == "reference" ? QStringLiteral("参考资料")
                : asset.kind == "source" ? QStringLiteral("源码素材") : QStringLiteral("图片素材")), m_assets);
        item->setData(Qt::UserRole, asset.id);
        item->setData(Qt::UserRole + 1, asset.path);
        item->setToolTip(asset.description + "\n" + asset.path);
        if (asset.id == selected) row = m_assets->count() - 1;
    }
    m_assets->setCurrentRow(row);
    showAsset();
}

void StyleLibraryView::showAsset()
{
    m_assetImage->setImage({});
    m_assetDetails->clear();
    if (!m_current || !m_assets->currentItem()) {
        m_assetImage->setText(QStringLiteral("此项目尚未登记素材。\n点击“登记图片素材”添加原图关联。"));
        return;
    }
    const auto id = m_assets->currentItem()->data(Qt::UserRole).toString();
    for (const auto& asset : m_currentAssets) if (asset.id == id) {
        m_assetDetails->setText(asset.name + "\n" + asset.description + "\n" + asset.path);
        if (asset.kind == "source") {
            m_assetImage->setText(QStringLiteral("源码素材\n\n双击左侧条目，在“源码”页查看。"));
            return;
        }
        if (m_tabs->currentIndex() == Assets && isVisible()) {
            QImageReader reader(StyleLibraryStore::resolve(m_current->root, asset.path));
            if (reader.size().isValid()) reader.setScaledSize(reader.size().scaled(1600, 1200, Qt::KeepAspectRatio));
            const auto image = QPixmap::fromImage(reader.read());
            m_assetImage->setImage(image);
            if (image.isNull()) m_assetImage->setText(QStringLiteral("素材文件不可用，请检查源目录。"));
        }
        return;
    }
}

void StyleLibraryView::suspendPreview()
{
    m_web->stop();
    m_previewProject.clear();
    m_previewStack->setCurrentIndex(0);
}

void StyleLibraryView::resumePreview() { startPreview(); }

void StyleLibraryView::startPreview()
{
    if (!m_current || m_loading || m_tabs->currentIndex() != Web || !isVisible() || m_paused) return;
    if (m_web->running() && m_previewProject == m_current->id) return;
    if (m_current->entry.isEmpty()) {
        m_previewStatus->setText(QStringLiteral("此项目尚未选择网页入口，可在“项目信息”中关联 HTML。"));
        return;
    }
    QString error;
    if (StyleLibraryStore::resolve(m_current->root, m_current->entry, &error).isEmpty()) {
        m_previewStatus->setText(QStringLiteral("网页入口不可用：") + error);
        return;
    }
    const auto snapshot = m_store.previewPath(m_library, m_current->id);
    if (!QDir().mkpath(QFileInfo(snapshot).absolutePath())) {
        m_previewStatus->setText(QStringLiteral("无法建立网页预览缓存目录。"));
        return;
    }
    m_previewProject = m_current->id;
    m_previewStack->setCurrentIndex(1);
    m_previewStatus->setText(QStringLiteral("正在加载本地网页…"));
    m_web->start(m_current->root, m_current->entry, snapshot);
}

void StyleLibraryView::addProject()
{
    if (!prepareToLeave()) return;
    const auto root = NocturneDialogs::getExistingDirectory(this, QStringLiteral("选择前端项目或素材目录"));
    if (root.isEmpty()) return;
    bool accepted = false;
    const auto name = NocturneDialogs::getText(this, QStringLiteral("项目名称"),
        QStringLiteral("为此目录设置显示名称"), QLineEdit::Normal, QFileInfo(root).fileName(), &accepted);
    if (!accepted) return;
    const auto storage = NocturneDialogs::chooseStorage(this, QStringLiteral("网页项目"));
    if (!storage) return;
    const auto entry = QFile::exists(QDir(root).filePath("index.html")) ? QString("index.html") : QString();
    QString error;
    StyleProjectInput input{name, root, entry};
    input.storage = *storage;
    const auto id = m_store.addProject(m_library, input, &error);
    if (id.isEmpty()) m_message->setText(error);
    else {
        m_search->clear();
        m_filter->setCurrentIndex(0);
        refreshProjects(id);
    }
}

void StyleLibraryView::chooseEntry()
{
    if (!m_current) return;
    const auto file = NocturneDialogs::getOpenFileName(this, QStringLiteral("选择项目内的网页入口"),
        m_current->root, QStringLiteral("网页 (*.html *.htm)"));
    if (file.isEmpty()) return;
    const auto relative = QDir(m_current->root).relativeFilePath(file);
    QString error;
    if (StyleLibraryStore::resolve(m_current->root, relative, &error).isEmpty()) m_message->setText(error);
    else {
        m_entry->setText(relative);
        m_message->setText(QStringLiteral("入口已选择，点击保存后生效。"));
    }
}

void StyleLibraryView::removeProject()
{
    if (!m_current) return;
    if (NocturneDialogs::question(this, QStringLiteral("移除项目关联"),
        QStringLiteral("移除此项目及素材的库内登记？磁盘原文件保留。")) != QMessageBox::Yes) return;
    QString error;
    if (!m_store.removeProject(m_library, m_current->id, &error)) m_message->setText(error);
    else {
        m_current.reset();
        refreshProjects();
    }
}

void StyleLibraryView::preserveProject()
{
    if (!m_current || !prepareToLeave()) return;
    if (NocturneDialogs::question(this, QStringLiteral("保存网页副本"),
        QStringLiteral("将网页和素材保存到夜航，并让此项目使用保存的副本？原目录保留，后续两份文件各自独立。")) != QMessageBox::Yes) return;
    suspendPreview();
    QString error;
    const auto id = m_current->id;
    if (!m_store.preserveProject(m_library, id, &error)) {
        m_message->setText(error);
        resumePreview();
    } else {
        loadProject(id, true);
        m_message->setText(QStringLiteral("已保存到夜航；原目录保留，副本随资料备份。"));
    }
}

void StyleLibraryView::addAsset()
{
    if (!m_current) return;
    const auto file = NocturneDialogs::getOpenFileName(this, QStringLiteral("选择项目内的图片"),
        m_current->root, QStringLiteral("图片 (*.png *.jpg *.jpeg *.webp *.gif)"));
    if (file.isEmpty()) return;
    QString error;
    if (m_store.addAsset(m_library, m_current->id, QDir(m_current->root).relativeFilePath(file),
        QFileInfo(file).completeBaseName(), "image", {}, &error).isEmpty()) m_message->setText(error);
    else refreshAssets();
}

void StyleLibraryView::readSource()
{
    m_code->clear();
    if (!m_current || m_sourceFiles->currentText().isEmpty()) return;
    QFile file(StyleLibraryStore::resolve(m_current->root, m_sourceFiles->currentText()));
    if (file.size() > 128 * 1024 || !file.open(QIODevice::ReadOnly)) {
        m_code->setPlainText(QStringLiteral("文件不可读或超过预览上限。"));
        return;
    }
    m_code->setPlainText(QString::fromUtf8(file.readAll()));
}

void StyleLibraryView::chooseSource()
{
    if (!m_current) return;
    const auto file = NocturneDialogs::getOpenFileName(this, QStringLiteral("查看项目源码"), m_current->root,
        QStringLiteral("前端文本 (*.html *.htm *.css *.js *.mjs *.json *.md *.txt *.svg)"));
    if (file.isEmpty()) return;
    QString error;
    const auto relative = QDir(m_current->root).relativeFilePath(file);
    if (StyleLibraryStore::resolve(m_current->root, relative, &error).isEmpty()) {
        m_message->setText(error);
        return;
    }
    if (m_sourceFiles->findText(relative) < 0) m_sourceFiles->addItem(relative);
    m_sourceFiles->setCurrentText(relative);
    readSource();
}

void StyleLibraryView::copyConfiguration()
{
    auto quoted = [](const QString& text) {
        const auto array = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(array.mid(1, array.size() - 2));
    };
    QApplication::clipboard()->setText("[mcp_servers.nocturne_styles]\ncommand = "
        + quoted(AiExchange::mcpExecutable())
        + "\nargs = [\"--mcp\", \"--style-library\", " + quoted(m_library) + "]\n");
    m_message->setText(QStringLiteral("已复制此网页资料库的 Codex 配置。"));
}

#include "StyleLibraryView.h"
#include "AiExchange.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "StarMapView.h"
#include "StylePreview.h"
#include <QApplication>
#include <QButtonGroup>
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
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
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
    void setCaption(const QString& text)
    {
        m_caption = text;
        update();
    }
protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        fit();
    }
    void paintEvent(QPaintEvent* event) override
    {
        QLabel::paintEvent(event);
        if (m_caption.isEmpty()) return;
        const auto& t = NocturneUi::theme();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!m_original.isNull()) {
            QColor veil = t.paper;
            veil.setAlpha(150);
            p.fillRect(rect(), veil);
        }
        p.setPen(Qt::NoPen);
        const QFontMetrics metrics(font());
        const auto lines = metrics.boundingRect(rect().adjusted(40, 0, -40, 0), Qt::AlignCenter | Qt::TextWordWrap, m_caption);
        p.setBrush(t.panel);
        p.drawRoundedRect(lines.adjusted(-22, -14, 22, 14), 12, 12);
        p.setPen(t.text);
        p.drawText(lines.adjusted(-2, -2, 2, 2), Qt::AlignCenter | Qt::TextWordWrap, m_caption);
    }
private:
    void fit()
    {
        if (!m_original.isNull())
            setPixmap(m_original.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    QPixmap m_original;
    QString m_caption;
};

namespace {
enum ProjectRole { StageRole = Qt::UserRole + 1, StaleRole, DescriptionRole, PictureRole };
constexpr QSize SmallPicture(84, 54), LargePicture(288, 180);

QColor stageTone(int stage)
{
    // The same hues as the star map, so one colour means one state everywhere.
    return workStageColor(stage == int(FrontendStage::Ready) ? WorkStage::Completed
        : stage == int(FrontendStage::InProgress) ? WorkStage::InProgress : WorkStage::Idea);
}

// One entry of the collection: its page, its name, how far along it is.
class ProjectDelegate final : public QStyledItemDelegate
{
public:
    ProjectDelegate(bool large, QObject* parent) : QStyledItemDelegate(parent), m_large(large) {}
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return m_large ? QSize(LargePicture.width() + 26, LargePicture.height() + 84) : QSize(180, 72);
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        using namespace NocturneUi;
        const auto& t = theme();
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRect box = m_large ? option.rect.adjusted(6, 6, -6, -6) : option.rect.adjusted(0, 2, -2, -2);
        if (hovered || (selected && !m_large)) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected && !m_large ? t.selected : t.hover);
            p->drawRoundedRect(box, 10, 10);
        }
        const QSize size = m_large ? LargePicture : SmallPicture;
        const QRect picture(box.left() + 7, m_large ? box.top() + 7 : box.center().y() - size.height() / 2, size.width(), size.height());
        QPainterPath frame;
        frame.addRoundedRect(picture, m_large ? 8 : 6, m_large ? 8 : 6);
        p->fillPath(frame, t.rail);
        const auto image = index.data(PictureRole).value<QPixmap>();
        if (!image.isNull()) {
            p->setClipPath(frame);
            p->drawPixmap(picture, image);
            p->setClipping(false);
        } else {
            const int side = m_large ? 34 : 20;
            icon(Glyph::Image, t.border.lighter(130)).paint(p, QRect(picture.center() - QPoint(side / 2, side / 2), QSize(side, side)));
        }
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(selected ? t.muted : t.border, 1));
        p->drawPath(frame);

        const int left = m_large ? picture.left() + 2 : picture.right() + 13;
        const int right = box.right() - 8;
        int y = m_large ? picture.bottom() + 10 : box.center().y() - 21;
        QFont font(sansFamily());
        font.setPixelSize(m_large ? 15 : 14);
        font.setWeight(QFont::Medium);
        p->setFont(font);
        p->setPen(selected || m_large ? t.heading : t.text);
        p->drawText(QRect(left, y, right - left, 22), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, right - left));
        y += 23;
        p->setPen(Qt::NoPen);
        p->setBrush(stageTone(index.data(StageRole).toInt()));
        p->drawEllipse(QPointF(left + 4, y + 10), 3.2, 3.2);
        font.setPixelSize(12);
        font.setWeight(QFont::Normal);
        p->setFont(font);
        p->setPen(t.muted);
        QString state = frontendStageName(FrontendStage(index.data(StageRole).toInt()));
        if (index.data(StaleRole).toBool()) state += QStringLiteral("，待复核");
        if (const auto text = index.data(DescriptionRole).toString(); m_large && !text.isEmpty()) state += QStringLiteral("　") + text;
        p->drawText(QRect(left + 14, y, right - left - 14, 20), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(state, Qt::ElideRight, right - left - 14));
        if (option.state.testFlag(QStyle::State_HasFocus) && selected && m_large) {
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(t.accent, 1.2));
            p->drawRoundedRect(QRectF(box).adjusted(.5, .5, -.5, -.5), 10, 10);
        }
        p->restore();
    }
private:
    bool m_large;
};

QLabel* emptyPicture(QWidget* parent)
{
    // Three overlapping pages, the way a drawer of references looks when it opens.
    auto* label = new QLabel(parent);
    label->setObjectName("styleEmptyPicture");
    label->setAlignment(Qt::AlignCenter);
    return label;
}

QPixmap drawEmptyPicture(qreal scale)
{
    using namespace NocturneUi;
    const auto& t = theme();
    QPixmap image(QSize(280, 150) * scale);
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    const QList<QPair<QPointF, double>> sheets{{{84, 84}, -9}, {{196, 84}, 8}, {{140, 76}, 0}};
    for (int i = 0; i < sheets.size(); ++i) {
        p.save();
        p.translate(sheets[i].first);
        p.rotate(sheets[i].second);
        p.setPen(QPen(t.border, 1));
        p.setBrush(i == 2 ? t.panel : t.rail);
        p.drawRoundedRect(QRectF(-66, -44, 132, 88), 7, 7);
        p.setPen(Qt::NoPen);
        for (int k = 0; k < 3; ++k) { p.setBrush(t.muted); p.drawEllipse(QPointF(-57 + k * 7, -36), 1.6, 1.6); }
        p.setBrush(i == 2 ? t.glow : t.selected);
        p.drawRoundedRect(QRectF(-58, -26, i == 1 ? 50 : 116, 32), 3, 3);
        p.setBrush(t.border);
        for (int k = 0; k < 3; ++k) p.drawRoundedRect(QRectF(-58 + k * 40, 14, 34, 20), 3, 3);
        if (i == 2) { p.setBrush(t.accent); p.drawEllipse(QPointF(38, -12), 4, 4); }
        p.restore();
    }
    return image;
}
}

StyleLibraryView::StyleLibraryView(Database& database, const QString& library, QWidget* parent)
    : QWidget(parent), m_store(database), m_library(library), m_dataDirectory(database.dataDirectory())
{
    using namespace NocturneUi;
    setObjectName("styleLibraryWorkspace");
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    m_navigation = new NocturneGlassPanel(this);
    m_navigation->setObjectName("styleNavigation");
    m_navigation->setFixedWidth(280);
    auto* nav = new QVBoxLayout(m_navigation);
    nav->setContentsMargins(14, 16, 14, 14);
    nav->setSpacing(9);
    auto* caption = new QHBoxLayout;
    caption->setContentsMargins(5, 0, 0, 3);
    caption->setSpacing(6);
    auto* label = new QLabel(QStringLiteral("网页资料库"));
    label->setObjectName("sectionCaption");
    caption->addWidget(label);
    m_count = new QLabel;
    m_count->setObjectName("libraryCount");
    caption->addWidget(m_count);
    caption->addStretch();
    auto* add = new QPushButton;
    add->setObjectName("addStyleProject");
    add->setProperty("iconTone", QStringLiteral("primary"));
    add->setFixedSize(34, 32);
    add->setToolTip(QStringLiteral("对接项目目录"));
    add->setAccessibleName(add->toolTip());
    setGlyph(add, Glyph::Plus);
    caption->addWidget(add);
    nav->addLayout(caption);
    connect(add, &QPushButton::clicked, this, &StyleLibraryView::addProject);
    m_search = new QLineEdit;
    m_search->setObjectName("styleProjectSearch");
    m_search->setPlaceholderText(QStringLiteral("搜索项目与说明"));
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
    refresh->setToolTip(QStringLiteral("重新读取项目"));
    refresh->setAccessibleName(refresh->toolTip());
    refresh->setFixedSize(32, 32);
    setGlyph(refresh, Glyph::Refresh);
    filterRow->addWidget(refresh);
    m_galleryButton = new QToolButton;
    m_galleryButton->setObjectName("styleGalleryButton");
    m_galleryButton->setToolTip(QStringLiteral("画廊，把所有项目铺开看"));
    m_galleryButton->setAccessibleName(QStringLiteral("画廊"));
    m_galleryButton->setCheckable(true);
    m_galleryButton->setFixedSize(32, 32);
    setGlyph(m_galleryButton, Glyph::Template);
    filterRow->addWidget(m_galleryButton);
    connect(m_galleryButton, &QToolButton::toggled, this, &StyleLibraryView::showGallery);
    nav->addLayout(filterRow);
    m_projects = new QListWidget;
    m_projects->setObjectName("styleProjects");
    m_projects->setAccessibleName(QStringLiteral("网页资料库项目列表"));
    m_projects->setItemDelegate(new ProjectDelegate(false, m_projects));
    m_projects->setMouseTracking(true);
    m_projects->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_projects->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    nav->addWidget(m_projects, 1);
    auto* back = new QPushButton(QStringLiteral("返回笔记"), m_navigation);
    back->setObjectName("returnToNotesButton");
    setGlyph(back, Glyph::ArrowLeft);
    nav->addWidget(back);
    connect(back, &QPushButton::clicked, this, &StyleLibraryView::notesRequested);
    row->addWidget(m_navigation);

    auto* body = new NocturnePaperPanel(this);
    body->setObjectName("styleLibraryBody");
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* header = new QFrame;
    header->setObjectName("styleWorkspaceHeader");
    auto* headerRow = new QHBoxLayout(header);
    headerRow->setContentsMargins(24, 14, 18, 12);
    headerRow->setSpacing(10);
    auto* names = new QVBoxLayout;
    names->setSpacing(1);
    m_heading = new QLabel(QStringLiteral("网页资料库"));
    m_heading->setObjectName("styleWorkspaceHeading");
    m_heading->setTextFormat(Qt::PlainText);
    m_heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    names->addWidget(m_heading);
    m_location = new QLabel;
    m_location->setObjectName("styleProjectLocation");
    m_location->setTextFormat(Qt::PlainText);
    m_location->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    names->addWidget(m_location);
    headerRow->addLayout(names, 1);
    m_stageLabel = new QLabel;
    m_stageLabel->setObjectName("styleStageBadge");
    m_stageLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    headerRow->addWidget(m_stageLabel, 0, Qt::AlignVCenter);
    m_confirm = new QPushButton(QStringLiteral("确认当前版本"));
    m_confirm->setObjectName("confirmStyleProject");
    m_confirm->setToolTip(QStringLiteral("源文件在上次确认后有改动。看过没问题，就把现在的样子记为已完善。"));
    m_confirm->hide();
    headerRow->addWidget(m_confirm);
    connect(m_confirm, &QPushButton::clicked, this, &StyleLibraryView::saveProject);
    m_shared = new QCheckBox(QStringLiteral("Codex 共享"));
    m_shared->setObjectName("styleLibraryShared");
    m_shared->setToolTip(QStringLiteral("读取此库，并按你的指令登记项目与素材；保留源文件，与文档资料库分别授权"));
    headerRow->addWidget(m_shared);
    auto* config = new QToolButton;
    config->setObjectName("copyStyleConfiguration");
    config->setToolTip(QStringLiteral("复制 MCP 配置"));
    config->setAccessibleName(config->toolTip());
    config->setFixedSize(34, 34);
    setGlyph(config, Glyph::Link);
    headerRow->addWidget(config);
    connect(config, &QToolButton::clicked, this, &StyleLibraryView::copyConfiguration);
    layout->addWidget(header);
    m_content = new QStackedWidget;
    auto* emptyPage = new QWidget;
    auto* emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->setSpacing(14);
    emptyLayout->addStretch(2);
    emptyLayout->addWidget(emptyPicture(emptyPage));
    m_empty = new QLabel(QStringLiteral("让喜欢的界面，有处可寻"));
    m_empty->setObjectName("styleLibraryEmpty");
    m_empty->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_empty);
    auto* emptyHint = new QLabel(QStringLiteral("对接一个网页项目或素材目录，在这里直接预览。源文件留在原处，不会改动。"));
    emptyHint->setObjectName("mutedLabel");
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);
    emptyLayout->addWidget(emptyHint);
    auto* emptyAdd = new QPushButton(QStringLiteral("对接项目目录"));
    emptyAdd->setObjectName("addFirstStyleProject");
    emptyAdd->setProperty("primaryAction", true);
    emptyLayout->addWidget(emptyAdd, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(3);
    connect(emptyAdd, &QPushButton::clicked, this, &StyleLibraryView::addProject);
    m_content->addWidget(emptyPage);
    m_tabs = new QTabWidget;
    m_tabs->setObjectName("styleTabs");
    m_content->addWidget(m_tabs);
    m_gallery = new QListWidget;
    m_gallery->setObjectName("styleGallery");
    m_gallery->setAccessibleName(QStringLiteral("全部网页项目的画廊"));
    m_gallery->setViewMode(QListView::IconMode);
    m_gallery->setResizeMode(QListView::Adjust);
    m_gallery->setMovement(QListView::Static);
    m_gallery->setSpacing(6);
    m_gallery->setUniformItemSizes(true);
    m_gallery->setMouseTracking(true);
    m_gallery->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_gallery->setItemDelegate(new ProjectDelegate(true, m_gallery));
    m_content->addWidget(m_gallery);
    auto enter = [this](QListWidgetItem* item) {
        const auto id = item->data(Qt::UserRole).toString();
        m_galleryButton->setChecked(false);
        selectProject(id);
    };
    connect(m_gallery, &QListWidget::itemClicked, this, enter);
    connect(m_gallery, &QListWidget::itemActivated, this, [this, enter](QListWidgetItem* item) {
        if (m_galleryButton->isChecked()) enter(item);
    });
    layout->addWidget(m_content, 1);
    row->addWidget(body, 1);

    auto* page = new QWidget;
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(18, 14, 18, 14);
    auto* previewRow = new QHBoxLayout;
    previewRow->setSpacing(4);
    m_play = new QPushButton(QStringLiteral("重新加载"));
    m_play->setObjectName("startStylePreview");
    previewRow->addWidget(m_play);
    m_play->setProperty("textAction", true);
    setGlyph(m_play, Glyph::Refresh);
    auto* stop = new QPushButton(QStringLiteral("停止"));
    stop->setToolTip(QStringLiteral("停止预览并回收浏览器占用的内存"));
    stop->setProperty("textAction", true);
    setGlyph(stop, Glyph::Stop);
    stop->setObjectName("stopStylePreview");
    previewRow->addWidget(stop);
    auto* snapshot = new QPushButton(QStringLiteral("更新缩略图"));
    snapshot->setObjectName("captureStylePreview");
    snapshot->setToolTip(QStringLiteral("用当前画面替换列表和画廊里的缩略图"));
    snapshot->setProperty("textAction", true);
    setGlyph(snapshot, Glyph::Camera);
    previewRow->addWidget(snapshot);
    m_previewStatus = new QLabel;
    m_previewStatus->setObjectName("stylePreviewStatus");
    m_previewStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    previewRow->addSpacing(8);
    previewRow->addWidget(m_previewStatus, 1);
    auto* widths = new QButtonGroup(this);
    for (const auto& [glyph, width, name] : { std::tuple(Glyph::Desktop, 0, QStringLiteral("铺满")),
             std::tuple(Glyph::Tablet, 768, QStringLiteral("平板宽度 768")), std::tuple(Glyph::Phone, 390, QStringLiteral("手机宽度 390")) }) {
        auto* button = new QToolButton;
        button->setObjectName(QStringLiteral("previewWidth_%1").arg(width));
        button->setToolTip(name);
        button->setAccessibleName(name);
        button->setCheckable(true);
        button->setChecked(!width);
        button->setFixedSize(32, 32);
        setGlyph(button, glyph);
        widths->addButton(button);
        previewRow->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, w = width] { setPreviewWidth(w); });
    }
    previewRow->addSpacing(6);
    auto* outside = new QToolButton;
    outside->setObjectName("openStyleEntry");
    outside->setToolTip(QStringLiteral("用系统浏览器打开"));
    outside->setAccessibleName(outside->toolTip());
    outside->setFixedSize(32, 32);
    setGlyph(outside, Glyph::Export);
    previewRow->addWidget(outside);
    connect(outside, &QToolButton::clicked, this, [this] {
        if (!m_current || m_current->entry.isEmpty()) return;
        const auto file = StyleLibraryStore::resolve(m_current->root, m_current->entry);
        if (!file.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(file));
    });
    pageLayout->addLayout(previewRow);
    m_previewStack = new QStackedWidget;
    m_poster = new StylePoster;
    m_poster->setObjectName("stylePreviewPlaceholder");
    m_poster->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_poster->setAlignment(Qt::AlignCenter);
    m_previewStack->addWidget(m_poster);
    m_webFrame = new QWidget;
    m_webFrame->setObjectName("stylePreviewFrame");
    auto* frameLayout = new QHBoxLayout(m_webFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    m_web = new StylePreview;
    // Side springs only take what the chosen width leaves over.
    frameLayout->addStretch(1);
    frameLayout->addWidget(m_web, 1000);
    frameLayout->addStretch(1);
    m_previewStack->addWidget(m_webFrame);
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
        m_previewStatus->setText(QStringLiteral("预览已停止"));
        showPoster(QStringLiteral("这是上次的画面。点“重新加载”继续浏览。"));
    });
    connect(snapshot, &QPushButton::clicked, m_web, &StylePreview::capture);
    connect(m_web, &StylePreview::loaded, this, [this] {
        m_previewStatus->setText(QStringLiteral("已就绪，只加载项目目录内的资源"));
    });
    connect(m_web, &StylePreview::failed, this, [this](const QString& error) {
        m_previewStatus->setText(error);
        m_previewStatus->setToolTip(error);
        m_previewStack->setCurrentIndex(0);
        showPoster(error);
        m_previewProject.clear();
    });
    connect(m_web, &StylePreview::snapshotSaved, this, [this](const QString&) {
        m_previewStatus->setText(QStringLiteral("缩略图已更新"));
        refreshThumbnails();
    });

    auto* assetPage = new QWidget;
    auto* assetLayout = new QVBoxLayout(assetPage);
    assetLayout->setContentsMargins(18, 14, 18, 14);
    auto* assetRow = new QHBoxLayout;
    auto* addImage = new QPushButton(QStringLiteral("登记图片素材"));
    addImage->setObjectName("addStyleAsset");
    setGlyph(addImage, Glyph::Plus);
    assetRow->addWidget(addImage);
    auto* removeImage = new QPushButton(QStringLiteral("移除素材关联"));
    removeImage->setObjectName("removeStyleAsset");
    removeImage->setProperty("textAction", true);
    setGlyph(removeImage, Glyph::Close);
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
            say(error);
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
    overview->setMaximumWidth(860);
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
    setGlyph(folder, Glyph::Folder);
    fileRow->addWidget(folder);
    auto* copyPath = new QPushButton(QStringLiteral("复制完整路径"));
    copyPath->setObjectName("copyStyleProjectPath");
    setGlyph(copyPath, Glyph::Copy);
    fileRow->addWidget(copyPath);
    connect(copyPath,&QPushButton::clicked,this,[this] {
        if (!m_current) return;
        QApplication::clipboard()->setText(QDir::toNativeSeparators(m_current->root));
        say(QStringLiteral("已复制当前文件夹的完整路径。"));
    });
    m_preserve = new QPushButton(QStringLiteral("保存副本到夜航…"));
    m_preserve->setObjectName("preserveStyleProject");
    setGlyph(m_preserve, Glyph::Archive);
    fileRow->addWidget(m_preserve);
    connect(m_preserve, &QPushButton::clicked, this, &StyleLibraryView::preserveProject);
    auto* remove = new QPushButton(QStringLiteral("移除关联"));
    remove->setObjectName("removeStyleProject");
    remove->setProperty("textAction", true);
    setGlyph(remove, Glyph::Trash);
    fileRow->addWidget(remove);
    fileRow->addStretch();
    info->addLayout(fileRow);
    info->addStretch();
    scroll->setWidget(overview);
    scroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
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
    m_message->setContentsMargins(24, 8, 22, 10);
    m_message->hide();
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
            say(error);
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
    // A mouse click should not leave a focus ring behind; Tab still reaches every button.
    for (auto* button : findChildren<QPushButton*>()) button->setFocusPolicy(Qt::TabFocus);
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

void StyleLibraryView::say(const QString& message)
{
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
}

void StyleLibraryView::refreshHeader()
{
    const bool gallery = m_content->currentWidget() == m_gallery;
    const bool project = m_current && !gallery;
    m_heading->setText(gallery ? QStringLiteral("画廊") : m_current ? m_current->name : QStringLiteral("网页资料库"));
    m_heading->setToolTip(m_heading->text());
    m_location->setText(gallery ? QStringLiteral("点一张，进入它的网页") : m_current ? locationLabel(*m_current) : QString());
    m_location->setToolTip(m_location->text());
    m_location->setVisible(!m_location->text().isEmpty());
    m_stageLabel->setVisible(project);
    m_confirm->setVisible(project && m_current->stale);
    if (project)
        m_stageLabel->setText(QStringLiteral("<span style='color:%1'>●</span>&nbsp; %2")
            .arg(stageTone(int(m_current->stage)).name(), frontendStageName(m_current->stage)
                + (m_current->stale ? QStringLiteral("，待复核") : QString())));
}

void StyleLibraryView::showGallery(bool on)
{
    if (on) {
        suspendPreview();
        m_content->setCurrentWidget(m_gallery);
        refreshThumbnails();
        m_gallery->setFocus();
    } else {
        for (int i = 0; i < m_gallery->count(); ++i) m_gallery->item(i)->setData(PictureRole, {});
        m_content->setCurrentIndex(m_current ? 1 : 0);
        m_paused = false;
        startPreview();
    }
    refreshHeader();
}

QPixmap StyleLibraryView::thumbnail(const StyleProject& project, const QSize& size) const
{
    auto file = m_store.previewPath(m_library, project.id);
    if (!QFile::exists(file)) {
        file.clear();
        // Material collections have no page to photograph; their first picture stands in.
        for (const auto& asset : m_store.assets(m_library, project.id))
            if (asset.kind != "source") { file = StyleLibraryStore::resolve(project.root, asset.path); break; }
    }
    if (file.isEmpty()) return {};
    QImageReader reader(file);
    const qreal scale = devicePixelRatioF();
    const QSize target = size * scale;
    if (reader.size().isValid()) reader.setScaledSize(reader.size().scaled(target, Qt::KeepAspectRatioByExpanding));
    auto image = reader.read();
    if (image.isNull()) return {};
    // Keep the top of a page: that is where its character shows.
    image = image.copy(QRect(QPoint((image.width() - target.width()) / 2, 0), target));
    auto picture = QPixmap::fromImage(image);
    picture.setDevicePixelRatio(scale);
    return picture;
}

void StyleLibraryView::refreshThumbnails()
{
    if (!isVisible()) return;
    const bool gallery = m_content->currentWidget() == m_gallery;
    for (int i = 0; i < m_projects->count(); ++i) {
        const auto project = m_store.project(m_library, m_projects->item(i)->data(Qt::UserRole).toString());
        if (!project) continue;
        m_projects->item(i)->setData(PictureRole, thumbnail(*project, SmallPicture));
        if (gallery && i < m_gallery->count()) m_gallery->item(i)->setData(PictureRole, thumbnail(*project, LargePicture));
    }
}

void StyleLibraryView::setPreviewWidth(int width)
{
    m_web->setMaximumWidth(width ? width : QWIDGETSIZE_MAX);
    m_previewStatus->setText(width ? QStringLiteral("按 %1 像素宽显示").arg(width) : QStringLiteral("按窗口宽度显示"));
}

void StyleLibraryView::showPoster(const QString& message)
{
    m_poster->setImage(m_current && isVisible() ? QPixmap(m_store.previewPath(m_library, m_current->id)) : QPixmap());
    m_poster->setCaption(message);
}

void StyleLibraryView::setNavigationWidth(int width) { m_navigation->setFixedWidth(width); }
void StyleLibraryView::setNavigationVisible(bool visible) { m_navigation->setVisible(visible); }

void StyleLibraryView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    m_dataVersion = m_store.dataVersion();
    m_updates->start();
    refreshAssets();
    if (auto* picture = findChild<QLabel*>("styleEmptyPicture")) picture->setPixmap(drawEmptyPicture(devicePixelRatioF()));
    refreshThumbnails();
    startPreview();
}

void StyleLibraryView::hideEvent(QHideEvent* event)
{
    suspendPreview();
    m_updates->stop();
    m_assetImage->setImage({});
    m_poster->setImage({});
    for (int row = 0; row < m_assets->count(); ++row) m_assets->item(row)->setIcon({});
    for (auto* list : {m_projects, m_gallery})
        for (int row = 0; row < list->count(); ++row) list->item(row)->setData(PictureRole, {});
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
        say(error.isEmpty() ? QStringLiteral("无法检查资料库更新。") : error);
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
    m_gallery->clear();
    QString error;
    const auto projects = m_store.projects(m_library, m_search->text(), &error);
    int selected = -1;
    for (const auto& project : projects) {
        if (!m_filter->currentData().toString().isEmpty()
            && m_filter->currentData().toString() != frontendStageKey(project.stage)) continue;
        for (auto* list : {m_projects, m_gallery}) {
            auto* item = new QListWidgetItem(project.name, list);
            item->setData(Qt::UserRole, project.id);
            item->setData(StageRole, int(project.stage));
            item->setData(StaleRole, project.stale);
            item->setData(DescriptionRole, project.description.simplified());
            item->setToolTip(locationLabel(project));
        }
        if (project.id == keep) selected = m_projects->count() - 1;
    }
    m_count->setText(QString::number(m_projects->count()));
    refreshThumbnails();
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
    if (!error.isEmpty()) say(error);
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
    say({});
    if (!m_galleryButton->isChecked() || !m_current) {
        const QSignalBlocker blocker(m_galleryButton);
        m_galleryButton->setChecked(false);
        m_content->setCurrentIndex(m_current ? 1 : 0);
    }
    m_galleryButton->setEnabled(m_current.has_value());
    refreshHeader();
    if (!m_current) {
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
        say(error);
        m_tabs->setCurrentIndex(Overview);
        return false;
    }
    refreshProjects(project.id);
    say(QStringLiteral("项目说明与前端阶段已保存。"));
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
    if (!m_current || m_loading || m_tabs->currentIndex() != Web || !isVisible() || m_paused
        || m_content->currentWidget() == m_gallery) return;
    if (m_web->running() && m_previewProject == m_current->id) return;
    if (m_current->entry.isEmpty()) {
        m_previewStatus->setText(QStringLiteral("尚未选择网页入口"));
        showPoster(QStringLiteral("此项目还没有网页入口，可在“项目信息”里选择 HTML。"));
        return;
    }
    QString error;
    if (StyleLibraryStore::resolve(m_current->root, m_current->entry, &error).isEmpty()) {
        m_previewStatus->setText(QStringLiteral("网页入口不可用"));
        showPoster(QStringLiteral("网页入口不可用：") + error);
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
    if (id.isEmpty()) say(error);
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
    if (StyleLibraryStore::resolve(m_current->root, relative, &error).isEmpty()) say(error);
    else {
        m_entry->setText(relative);
        say(QStringLiteral("入口已选择，点击保存后生效。"));
    }
}

void StyleLibraryView::removeProject()
{
    if (!m_current) return;
    if (NocturneDialogs::question(this, QStringLiteral("移除项目关联"),
        QStringLiteral("移除此项目及素材的库内登记？磁盘原文件保留。")) != QMessageBox::Yes) return;
    QString error;
    if (!m_store.removeProject(m_library, m_current->id, &error)) say(error);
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
        say(error);
        resumePreview();
    } else {
        loadProject(id, true);
        say(QStringLiteral("已保存到夜航；原目录保留，副本随资料备份。"));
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
        QFileInfo(file).completeBaseName(), "image", {}, &error).isEmpty()) say(error);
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
        say(error);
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
    say(QStringLiteral("已复制此网页资料库的 Codex 配置。"));
}

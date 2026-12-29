#include "MainWindow.h"
#include "StarMapView.h"
#include "DesktopControl.h"
#include "PdfReader.h"
#include "PdfDocument.h"

#include "BackupManager.h"
#include "Branding.h"
#include "Database.h"
#include "GlobalHotkey.h"
#include "NoteEditor.h"
#include "FolderComboBox.h"
#include "DocumentOutline.h"
#include "WorkspaceStore.h"
#include "MemoryLibrary.h"
#include "StyleLibraryView.h"
#include "FindBar.h"
#include "MathSupport.h"
#include <QPlainTextEdit>
#include <QScrollBar>
#include "NotebookTree.h"
#include "DocumentImporter.h"
#include "NocturneStyle.h"
#include "Appearance.h"
#include "DepthRuler.h"
#include "HomeView.h"
#include "SkyPaint.h"
#include <QScopedValueRollback>
#include <QPainter>
#include <QPixmapCache>
#include "NocturneDialogs.h"
#include "StickyNoteWindow.h"
#include "WindowChrome.h"

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QBuffer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDialog>
#include <QKeySequenceEdit>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSaveFile>
#include <QShortcut>
#include <QStackedWidget>
#include <QProgressBar>
#include <QResizeEvent>
#include <QScreen>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QSize>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextList>
#include <QTextListFormat>
#include <QTime>
#include <QTimer>
#include <QThread>
#include <QToolButton>
#include <QUuid>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <memory>
#include <utility>

namespace {
constexpr int kAutoSaveDelayMs = 650;
constexpr int kSearchDelayMs = 180;
constexpr int kMaxStoredImageSide = 1800;
constexpr int kNoteCacheMaxKiB = 24 * 1024;

// Keep the divider out of the text document and the clipboard.
// It carries the moon of the night the note was created.
class PageRule final : public QWidget {
public:
    using QWidget::QWidget;
    void setNight(const QDateTime& created)
    {
        m_created = created.isValid();
        if (m_created) {
            const auto moon = Sky::moon(created);
            m_elongation = moon.elongation;
            setToolTip(QStringLiteral("创建那天的月亮：%1，被照亮 %2%").arg(Sky::phaseName(moon.elongation))
                           .arg(qRound(moon.illumination * 100)));
        } else setToolTip({});
        update();
    }
    void paintEvent(QPaintEvent*) override
    {
        using namespace NocturneUi;
        if (profile().compact) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const qreal y = height() / 2. + .5;
        const bool south = Sky::observer().latitude < 0;
        auto scale = [&](qreal from, qreal to, qreal direction) {
            // A chart scale: long mark every fifth step, fading outwards.
            const int count = int(std::abs(to - from) / 9);
            for (int i = 0; i <= count; ++i) {
                QColor ink = t.muted;
                ink.setAlphaF(float(.75 * (1 - double(i) / (count + 1))));
                p.fillRect(QRectF(from + direction * i * 9, y - (i % 5 ? 1.5 : 3.5), 1, i % 5 ? 3 : 7), ink);
            }
        };
        if (profile().id == "reading") {
            const qreal x = width() / 2.;
            scale(x + 17, x + 17 + 81, 1);
            scale(x - 18, x - 18 - 81, -1);
            if (m_created) paintMoon(p, {x, y}, 6.5, m_elongation, south);
        } else {
            const qreal from = m_created ? 21 : 0;
            if (m_created) paintMoon(p, {7, y}, 6, m_elongation, south);
            scale(from, width() - 2, 1);
        }
    }
private:
    double m_elongation = 0;
    bool m_created = false;
};

class TonightMoon final : public QWidget {
public:
    explicit TonightMoon(QWidget* parent) : QWidget(parent) { setFixedSize(116, 116); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const auto place = Sky::observer();
        const auto moon = Sky::moon(Sky::night(QDateTime::currentDateTime(), place).moment);
        NocturneUi::paintMoon(p, QRectF(rect()).center(), 46, moon.elongation, place.latitude < 0);
    }
};

// The brand mark opens tonight's page. Its lamp turns warm while you are there.
class HomeButton final : public QToolButton {
public:
    using QToolButton::QToolButton;
    void paintEvent(QPaintEvent*) override
    {
        const auto& t = NocturneUi::theme();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || hasFocus()) {
            p.setPen(hasFocus() ? QPen(t.accent) : QPen(Qt::NoPen));
            p.setBrush(t.hover);
            p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 10, 10);
        }
        NocturneUi::paintMoonMark(p, QRect((width() - 30) / 2, (height() - 30) / 2, 30, 30), isChecked() ? t.accent : t.primary);
    }
};

class CommandField final : public QToolButton {
public:
    explicit CommandField(QWidget* parent) : QToolButton(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumWidth(40);
        setMaximumWidth(360);
        setFixedHeight(30);
    }
    QSize sizeHint() const override { return {360, 30}; }
    QSize minimumSizeHint() const override { return {40, 30}; }
    void paintEvent(QPaintEvent*) override
    {
        using namespace NocturneUi;
        const auto& t = theme();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(hasFocus() ? t.accent : underMouse() ? t.muted : t.border));
        p.setBrush(underMouse() ? t.hover : t.paper);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 9, 9);
        icon().paint(&p, QRect(11, (height() - 16) / 2, 16, 16));
        int right = width() - 12;
        QFont font(instrumentFamily());
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(t.muted);
        const int hint = p.fontMetrics().horizontalAdvance("Ctrl P");
        if (width() > 210) {
            p.drawText(QRect(right - hint, 0, hint, height()), Qt::AlignVCenter, "Ctrl P");
            right -= hint + 10;
        }
        font.setFamily(sansFamily());
        p.setFont(font);
        p.setPen(underMouse() ? t.text : t.muted);
        if (right - 35 > 30)
            p.drawText(QRect(35, 0, right - 35, height()), Qt::AlignVCenter,
                       p.fontMetrics().elidedText(text(), Qt::ElideRight, right - 35));
    }
};

QHash<qint64, QString> folderPaths(const QList<FolderRecord>& folders)
{
    return FolderComboBox::folderPaths(folders);
}

QString databaseErrorText(const QString& action, const QString& error)
{
    return error.isEmpty() ? action : QStringLiteral("%1：%2").arg(action, error);
}
}

MainWindow::MainWindow(Database* database, QWidget* parent)
    : QMainWindow(parent, Qt::Window | Qt::FramelessWindowHint)
    , m_database(database)
{
    m_noteCache.setMaxCost(kNoteCacheMaxKiB);
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(NocturneBrand::chineseName());
    setWindowIcon(NocturneBrand::appIcon());
    qApp->setStyle(QStringLiteral("Fusion"));
    loadThemeFiles();
    NocturneUi::setTheme(QSettings().value(QStringLiteral("appearance/theme"),
                                          QStringLiteral("night")).toString());
    NocturneUi::setProfile(NocturneUi::readLayout());
    m_todoRequested = QSettings().value(QStringLiteral("appearance/showTodos"), true).toBool();
    resize(1440, 900);
    setMinimumSize(920, 600);

    buildTray();
    restoreWindowState();

    QSettings settings;
    QKeySequence configuredSequence(
        settings.value(GlobalHotkey::settingsKey(),
                       GlobalHotkey::portableText(GlobalHotkey::defaultSequence()))
            .toString(),
        QKeySequence::PortableText);
    QString hotkeyValidationError;
    if (!GlobalHotkey::validate(configuredSequence, &hotkeyValidationError)) {
        configuredSequence = GlobalHotkey::defaultSequence();
        settings.setValue(GlobalHotkey::settingsKey(),
                          GlobalHotkey::portableText(configuredSequence));
    }
    m_globalHotkey = new GlobalHotkey(winId(),
                                      configuredSequence,
                                      [this] { summonSticky(); },
                                      this);
    if (!qApp->property("backgroundLaunch").toBool())
        ensureWorkspace();
    else
        applyTheme();
    updateGlobalHotkeyPresentation();
    if (!m_globalHotkey->isRegistered()) {
        setStatusMessage(
            QStringLiteral("%1 已被其他程序占用；可在“管理 → 唤笺快捷键”中更换")
                .arg(globalHotkeyText()),
            true);
    }

    QTimer::singleShot(0, this, &MainWindow::restorePinnedStickies);
    scheduleAutomaticBackup();
    auto* control=new DesktopControl(this);
    QString controlError;
    if(!control->listen(m_database->dataDirectory(),[this](const QString& action){return maintenanceRequest(action);},&controlError))
        setStatusMessage(QStringLiteral("后台保存退出接口未能启动：")+controlError,true);
}

void MainWindow::ensureWorkspace()
{
    if (m_workspaceStack || m_quitting)
        return;
    buildUi();
    buildWorkspaceUi();
    initializeCatalogUi();
    buildMenus();
    // Clicking keeps the caret in the page and leaves no focus ring; Tab still visits every button.
    for (auto* button : findChildren<QPushButton*>()) button->setFocusPolicy(Qt::TabFocus);
    applyTheme();
    connectSignals();
    updateAdaptiveLayout();
    updateGlobalHotkeyPresentation();
    refreshFolders();
    ensureFirstNote();
    refreshNotes();
    if (!QSettings().contains("appearance/showTodos")) {
        m_todoRequested = m_todoList->count() > 0;
        updateAdaptiveLayout();
    }
    m_listRefreshPending = false;
    if (!m_pendingStatus.isEmpty()) {
        setStatusMessage(m_pendingStatus, m_pendingWarning);
        m_pendingStatus.clear();
    }
    auto* indexRefresh = new QTimer(this);
    indexRefresh->setObjectName("libraryIndexRefreshTimer");
    m_indexRefreshTimer=indexRefresh;
    indexRefresh->setInterval(1500);
    connect(indexRefresh,&QTimer::timeout,this,[this,last=m_database->dataVersion()]() mutable {
        if (!isVisible() || (m_contentSuspended&&!m_graphActive) || hasPendingEdit() || m_sourceRefresh || QApplication::activeModalWidget()) return;
        const auto version=m_database->dataVersion();
        if (version<0 || version==last) return;
        last=version;
        refreshFolders(m_folderFilter->currentData().toLongLong());
        refreshNotes(m_currentNoteId,NotebookTree::Refresh::Preserve);
    });
    indexRefresh->start();
    updateSky();
    if (HomeView::opensAtLaunch() && !qApp->property("openStyleLibraryOnLaunch").toBool())
        QTimer::singleShot(0, this, &MainWindow::showHome);
    if (qApp->property("openStyleLibraryOnLaunch").toBool()) {
        QSettings().remove("styles/showOnNextLaunch");
        QTimer::singleShot(200, this, &MainWindow::showStyleLibrary);
    }
}

MainWindow::~MainWindow()
{
    if (m_spaceThread) {
        m_spaceThread->requestInterruption();
        m_spaceThread->wait();
        delete m_spaceThread;
    }
    if(m_sourceRefresh){m_sourceRefresh->requestInterruption();m_sourceRefresh->wait();}
    rememberReadingPosition();
    saveCurrentNote(true);
    for (StickyNoteWindow* window : m_stickyWindows) {
        if (window)
            window->flushSave();
    }

    QSettings settings;
    settings.setValue(QStringLiteral("main/geometry"), saveGeometry());

    if (m_backupThread) {
        m_backupThread->wait();
        delete m_backupThread;
        m_backupThread = nullptr;
    }
}

void MainWindow::buildUi()
{
    using namespace NocturneUi;
    auto* central = new NocturneBackdrop(this);
    central->setObjectName(QStringLiteral("windowShell"));
    auto* shell = new QVBoxLayout(central);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);

    auto* titleBar = new WindowDragArea(central, true);
    titleBar->setObjectName(QStringLiteral("appTitleBar"));
    titleBar->setFixedHeight(46);
    auto* titleRow = new QHBoxLayout(titleBar);
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(0);
    auto* logoCell = new QWidget(titleBar);
    logoCell->setObjectName(QStringLiteral("logoCell"));
    logoCell->setFixedSize(56, 46);
    m_homeButton = new HomeButton(logoCell);
    m_homeButton->setObjectName("homeButton");
    m_homeButton->setCheckable(true);
    m_homeButton->setProperty("windowChromeInteractive", true);
    m_homeButton->setFocusPolicy(Qt::NoFocus);
    m_homeButton->setAccessibleName(QStringLiteral("今夜"));
    m_homeButton->setToolTip(QStringLiteral("今夜：星空、接着写和未完的事 · Ctrl+Shift+H"));
    m_homeButton->setGeometry(8, 4, 40, 38);
    titleRow->addWidget(logoCell);
    titleRow->addSpacing(8);
    auto* brand = new QLabel(qApp->property("automationProfile").toBool()
        ? QStringLiteral("夜航 · 测试") : NocturneBrand::chineseName(), titleBar);
    brand->setObjectName(QStringLiteral("titleBrandName"));
    titleRow->addWidget(brand);
    titleRow->addSpacing(18);
    m_appMenuBar = new QMenuBar(titleBar);
    m_appMenuBar->setObjectName(QStringLiteral("appMenuBar"));
    m_appMenuBar->setNativeMenuBar(false);
    m_appMenuBar->setProperty("windowChromeInteractive", true);
    m_appMenuBar->setFixedHeight(34);
    titleRow->addWidget(m_appMenuBar, 0, Qt::AlignVCenter);
    titleRow->addSpacing(20);
    titleRow->addStretch(1);
    auto* commands = new CommandField(titleBar);
    commands->setObjectName("commandField");
    commands->setProperty("windowChromeInteractive", true);
    commands->setFocusPolicy(Qt::NoFocus);
    commands->setText(QStringLiteral("搜索笔记或命令"));
    commands->setToolTip(QStringLiteral("航令：找到任何笔记，或直接执行菜单里的命令 · Ctrl+P"));
    setGlyph(commands, Glyph::Search);
    titleRow->addWidget(commands, 12);
    titleRow->addStretch(1);
    titleRow->addSpacing(20);
    m_skyButton = new QToolButton(titleBar);
    m_skyButton->setObjectName("skyButton");
    m_skyButton->setProperty("windowChromeInteractive", true);
    m_skyButton->setFocusPolicy(Qt::NoFocus);
    m_skyButton->setCheckable(true);
    m_skyButton->setToolTip(m_homeButton->toolTip());
    m_skyButton->setIconSize(QSize(20, 20));
    m_skyButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    titleRow->addWidget(m_skyButton);
    connect(commands, &QToolButton::clicked, this, &MainWindow::showCommandPalette);
    for (auto* button : {m_homeButton, m_skyButton})
        connect(button, &QToolButton::clicked, this, [this] { homeActive() ? void(showNotes()) : showHome(); });
    auto* appearance = new QToolButton(titleBar);
    appearance->setObjectName("appearanceButton");
    appearance->setProperty("windowChromeInteractive", true);
    appearance->setFocusPolicy(Qt::ClickFocus);
    appearance->setText(QStringLiteral("外观"));
    appearance->setToolTip(QStringLiteral("布局、配色与自定义 · Ctrl+,"));
    appearance->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setGlyph(appearance, Glyph::Palette);
    titleRow->addWidget(appearance);
    titleRow->addSpacing(8);
    connect(appearance, &QToolButton::clicked, this, &MainWindow::showAppearance);

    auto windowButton = [titleBar, titleRow](Glyph glyph, const QString& name, const QString& tip) {
        auto* button = new QToolButton(titleBar);
        button->setObjectName(name);
        button->setToolTip(tip);
        button->setAccessibleName(tip);
        button->setProperty("windowChromeInteractive", true);
        button->setProperty("windowControl", true);
        button->setFixedSize(46, 45);
        button->setFocusPolicy(Qt::NoFocus);
        setGlyph(button, glyph);
        titleRow->addWidget(button);
        return button;
    };
    auto* minimize = windowButton(Glyph::Minimize, "windowMinimizeButton", QStringLiteral("最小化"));
    m_maximizeButton = windowButton(Glyph::Maximize, "windowMaximizeButton", QStringLiteral("最大化"));
    auto* close = windowButton(Glyph::Close, "windowCloseButton", QStringLiteral("关闭到系统托盘"));
    shell->addWidget(titleBar);

    auto* content = new QFrame(central);
    content->setObjectName("workspaceContent");
    auto* row = new QHBoxLayout(content);
    row->setContentsMargins(0, 0, 8, 8);
    row->setSpacing(0);
    auto* rail = new QFrame(content);
    rail->setObjectName(QStringLiteral("toolRail"));
    rail->setFixedWidth(56);
    auto* railLayout = new QVBoxLayout(rail);
    railLayout->setContentsMargins(8, 16, 8, 12);
    railLayout->setSpacing(9);
    auto railButton = [rail, railLayout](Glyph glyph, const QString& name, const QString& tip) {
        auto* button = new QToolButton(rail);
        button->setObjectName(name);
        button->setToolTip(tip);
        button->setAccessibleName(tip);
        button->setProperty("railButton", true);
        button->setProperty("iconTone", QStringLiteral("rail"));
        button->setFixedSize(40, 40);
        setGlyph(button, glyph);
        railLayout->addWidget(button);
        return button;
    };
    auto* libraryButton = railButton(Glyph::Notebook, "libraryButton", QStringLiteral("笔记目录"));
    libraryButton->setCheckable(true);
    libraryButton->setChecked(true);
    m_stickyButton = new QPushButton(rail);
    m_stickyButton->setObjectName(QStringLiteral("secondaryButton"));
    m_stickyButton->setAccessibleName(QStringLiteral("新建桌面便签"));
    m_stickyButton->setProperty("iconTone", QStringLiteral("rail"));
    m_stickyButton->setFixedSize(40, 40);
    setGlyph(m_stickyButton, Glyph::Sticky);
    railLayout->addWidget(m_stickyButton);
    auto* collect = railButton(Glyph::Book, "collectButton", QStringLiteral("收舟入册 · Ctrl+Shift+B"));
    auto* memoryButton=railButton(Glyph::Memory,"memoryLibraryButton",QStringLiteral("AI 资料库 · 项目航图"));
    connect(memoryButton,&QToolButton::clicked,this,&MainWindow::showMemoryLibrary);
    auto* stylesButton=railButton(Glyph::Image,"styleLibraryButton",QStringLiteral("网页资料库 · 网页与素材"));
    stylesButton->setCheckable(true);
    connect(stylesButton,&QToolButton::clicked,this,&MainWindow::showStyleLibrary);
    m_railTodoButton = railButton(Glyph::Todo, "railTodoButton", QStringLiteral("显示 / 收起待办"));
    m_railTodoButton->setCheckable(true);
    railLayout->addStretch();
    m_themeButton = railButton(Glyph::Palette, "themeButton", QStringLiteral("快速切换布局与配色"));
    connect(m_themeButton, &QToolButton::clicked, this, [this] { showQuickPanel(m_themeButton, false); });
    m_settingsButton = railButton(Glyph::Settings, "settingsButton", QStringLiteral("快捷设置与本地备份"));
    connect(m_settingsButton, &QToolButton::clicked, this, [this] { showQuickPanel(m_settingsButton, true); });
    row->addWidget(rail);

    m_workspaceStack = new QStackedWidget(content);
    m_workspaceStack->setObjectName("workspaceStack");
    auto* notesWorkspace = new QWidget;
    notesWorkspace->setObjectName("notesWorkspace");
    auto* noteRow = new QHBoxLayout(notesWorkspace);
    noteRow->setContentsMargins(0, 0, 0, 0);
    noteRow->setSpacing(0);
    m_workspaceStack->addWidget(notesWorkspace);
    row->addWidget(m_workspaceStack, 1);

    m_navigation = new NocturneGlassPanel(content);
    m_navigation->setObjectName(QStringLiteral("navigation"));
    m_navigation->setFixedWidth(profile().navigationWidth);
    auto* nav = new QVBoxLayout(m_navigation);
    nav->setContentsMargins(14, 16, 14, 12);
    nav->setSpacing(9);
    auto* captionRow = new QHBoxLayout;
    captionRow->setContentsMargins(5, 0, 0, 3);
    auto* caption = new QLabel(QStringLiteral("笔记"), m_navigation);
    caption->setObjectName(QStringLiteral("sectionCaption"));
    auto* count = new QLabel(m_navigation);
    count->setObjectName(QStringLiteral("libraryCount"));
    captionRow->addWidget(caption);
    captionRow->addSpacing(8);
    captionRow->addWidget(count,0,Qt::AlignVCenter);
    captionRow->addStretch();
    nav->addLayout(captionRow);
    m_newNoteButton = new QPushButton(QStringLiteral("新建"), m_navigation);
    m_newNoteButton->setObjectName(QStringLiteral("primaryButton"));
    m_newNoteButton->setAccessibleName(QStringLiteral("新建笔记"));
    m_newNoteButton->setProperty("iconTone", QStringLiteral("primary"));
    m_newNoteButton->setFixedSize(76, 32);
    m_newNoteButton->setToolTip(QStringLiteral("新建笔记 · Ctrl+N"));
    setGlyph(m_newNoteButton, Glyph::Plus);
    captionRow->addWidget(m_newNoteButton);

    m_searchEdit = new QLineEdit(m_navigation);
    m_searchEdit->setObjectName(QStringLiteral("searchEdit"));
    m_searchEdit->setAccessibleName(QStringLiteral("搜索笔记"));
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索笔记"));
    m_searchEdit->setToolTip(QStringLiteral("搜索标题与正文 · Ctrl+K"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumHeight(36);
    auto* searchIcon = m_searchEdit->addAction(QIcon(), QLineEdit::LeadingPosition);
    setGlyph(searchIcon, Glyph::Search);
    auto* hintLayout = new QHBoxLayout(m_searchEdit);
    hintLayout->setContentsMargins(0, 0, 10, 0);
    hintLayout->addStretch();
    auto* shortcutHint = new QLabel("Ctrl K", m_searchEdit);
    shortcutHint->setObjectName("searchHint");
    shortcutHint->setAttribute(Qt::WA_TransparentForMouseEvents);
    hintLayout->addWidget(shortcutHint);
    connect(m_searchEdit, &QLineEdit::textChanged, shortcutHint, [shortcutHint](const QString& text) {
        shortcutHint->setVisible(text.isEmpty());
    });
    nav->addWidget(m_searchEdit);
    auto* filterRow = new QHBoxLayout;
    filterRow->setSpacing(4);
    m_folderFilter = new FolderComboBox(m_navigation);
    m_folderFilter->setObjectName(QStringLiteral("folderFilter"));
    m_folderFilter->setAccessibleName(QStringLiteral("按分组筛选笔记"));
    m_folderFilter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_folderFilter->setMinimumContentsLength(7);
    m_folderManageButton = new QPushButton(m_navigation);
    m_folderManageButton->setObjectName(QStringLiteral("quietButton"));
    m_folderManageButton->setFixedSize(30, 32);
    m_folderManageButton->setToolTip(QStringLiteral("管理分组"));
    m_folderManageButton->setAccessibleName(QStringLiteral("管理分组"));
    setGlyph(m_folderManageButton, Glyph::More);
    filterRow->addWidget(m_folderFilter, 1);
    filterRow->addWidget(m_folderManageButton);
    filterRow->setObjectName("folderFilterRow");
    nav->addLayout(filterRow);
    m_noteList = new NotebookTree(m_navigation);
    m_noteList->setObjectName(QStringLiteral("noteList"));
    m_noteList->setAccessibleName(QStringLiteral("笔记列表"));
    m_noteList->setFrameShape(QFrame::NoFrame);


    m_noteList->setMouseTracking(true);

    m_noteList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_noteList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_noteList->setContextMenuPolicy(Qt::CustomContextMenu);
    nav->addWidget(m_noteList, 1);
    auto* navDivider = new QFrame(m_navigation);
    navDivider->setObjectName(QStringLiteral("separator"));
    navDivider->setFixedHeight(1);
    nav->addWidget(navDivider);
    auto* extensions = new QHBoxLayout;
    extensions->setObjectName("noteExtensions");
    extensions->setSpacing(4);
    nav->addLayout(extensions);
    m_noteCountLabel = new QLabel(m_navigation);
    m_noteCountLabel->setToolTip(NocturneBrand::motto());
    m_noteCountLabel->setObjectName(QStringLiteral("noteCount"));
    nav->addWidget(m_noteCountLabel);
    noteRow->addWidget(m_navigation);

    auto* editorPane = new NocturnePaperPanel(content);
    editorPane->setObjectName(QStringLiteral("editorPane"));
    auto* editorLayout = new QVBoxLayout(editorPane);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    editorLayout->setSpacing(0);
    auto* documentHeader = new QFrame(editorPane);
    documentHeader->setObjectName(QStringLiteral("documentHeader"));
    documentHeader->setFixedHeight(48);
    auto* headerRow = new QHBoxLayout(documentHeader);
    headerRow->setContentsMargins(14, 0, 16, 0);
    headerRow->setSpacing(5);
    auto panelSwitch = [this, documentHeader, headerRow](const QString& name, const QString& tip,
                                                        Glyph glyph, bool LayoutProfile::*field) {
        auto* button = new QToolButton(documentHeader);
        button->setObjectName(name);
        button->setAccessibleName(tip);
        button->setToolTip(tip);
        button->setCheckable(true);
        setGlyph(button, glyph);
        headerRow->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, field](bool checked) {
            auto p = profile();
            p.*field = checked;
            if (field == &LayoutProfile::directory) {
                m_searchRevealed = false;
                m_narrowTodoOverride = false;
            }
            setProfile(p);
            writeLayout(p);
            updateAdaptiveLayout();
        });
        return button;
    };
    m_directorySwitch = panelSwitch("showNavigationButton", QStringLiteral("显示或收起笔记目录"),
                                    Glyph::Directory, &LayoutProfile::directory);
    m_noteFolderCombo = new FolderComboBox(documentHeader);
    m_noteFolderCombo->setObjectName(QStringLiteral("noteFolderCombo"));
    m_noteFolderCombo->setToolTip(QStringLiteral("把当前笔记移动到分组"));
    m_noteFolderCombo->setFixedWidth(145);
    headerRow->addWidget(m_noteFolderCombo);
    headerRow->addStretch();
    m_formatSwitch = panelSwitch("toggleFormatButton", QStringLiteral("显示或收起格式工具"),
                                 Glyph::Format, &LayoutProfile::formatting);
    m_convertMathAction = new QAction(QStringLiteral("转换本文全部 LaTeX"), this);
    m_convertMathAction->setObjectName(QStringLiteral("convertAllMathAction"));
    m_convertMathAction->setIconText(QStringLiteral("转换公式"));
    setGlyph(m_convertMathAction, Glyph::Math);
    m_convertMathAction->setToolTip(QStringLiteral("扫描整篇正文，转换公式并保留源码；可一次撤销"));
    connect(m_convertMathAction, &QAction::triggered, this, &MainWindow::convertCurrentNoteMath);
    auto* convertMathButton = new QToolButton(documentHeader);
    convertMathButton->setObjectName(QStringLiteral("convertAllMathButton"));
    convertMathButton->setDefaultAction(m_convertMathAction);
    headerRow->addWidget(convertMathButton);
    m_outlineButton = new QToolButton(documentHeader);
    m_outlineButton->setObjectName(QStringLiteral("outlineButton"));
    m_outlineButton->setText(QStringLiteral("大纲")); m_outlineButton->setCheckable(true);
    m_outlineButton->setToolTip(QStringLiteral("按标题跳转 · Ctrl+Shift+O"));
    setGlyph(m_outlineButton, Glyph::Outline);
    m_outlineButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_outlineButton->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    headerRow->addWidget(m_outlineButton);
    m_outlineRequested = QSettings().value(QStringLiteral("navigation/showOutline"), false).toBool();
    connect(m_outlineButton, &QToolButton::clicked, this, [this](bool checked) {
        m_outlineRequested = checked;
        QSettings().setValue(QStringLiteral("navigation/showOutline"), checked);
        if (checked) m_outline->rebuild();
        updateAdaptiveLayout();
    });
    m_openStickyButton = new QToolButton(documentHeader);
    m_openStickyButton->setObjectName(QStringLiteral("openStickyButton"));
    m_openStickyButton->setText(QStringLiteral("编辑便签"));
    m_openStickyButton->setToolTip(QStringLiteral("在独立便签窗口中编辑正文"));
    setGlyph(m_openStickyButton, Glyph::Sticky);
    m_openStickyButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    headerRow->addWidget(m_openStickyButton);
    m_openStickyButton->hide();
    m_focusButton = new QToolButton(documentHeader);
    m_focusButton->setObjectName(QStringLiteral("focusButton"));
    m_focusButton->setText(QStringLiteral("专注"));
    m_focusButton->setCheckable(true);
    m_focusButton->setToolTip(QStringLiteral("专注写作 · F11；Esc 返回"));
    setGlyph(m_focusButton, Glyph::Focus);
    m_focusButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_focusButton->setFixedHeight(32);
    headerRow->addWidget(m_focusButton);
    m_todoToggleButton = new QToolButton(documentHeader);
    m_todoToggleButton->setObjectName(QStringLiteral("todoToggleButton"));
    m_todoToggleButton->setText(QStringLiteral("待办"));
    m_todoToggleButton->setCheckable(true);
    m_todoToggleButton->setToolTip(QStringLiteral("显示 / 收起待办"));
    setGlyph(m_todoToggleButton, Glyph::Todo);
    m_todoToggleButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_todoToggleButton->setFixedHeight(32);
    headerRow->addWidget(m_todoToggleButton);
    editorLayout->addWidget(documentHeader);

    m_formatBar = new QFrame(editorPane);
    m_formatBar->setObjectName(QStringLiteral("formatBar"));
    m_formatBar->setFixedHeight(44);
    auto* formatRow = new QHBoxLayout(m_formatBar);
    formatRow->setContentsMargins(10, 4, 10, 4);
    formatRow->setSpacing(2);
    auto tool = [this, formatRow](const QString& text, const QString& name,
                                  const QString& tip, bool checkable = false) {
        auto* button = new QToolButton(m_formatBar);
        button->setObjectName(name);
        button->setText(text);
        button->setToolTip(tip);
        button->setAccessibleName(tip);
        button->setCheckable(checkable);
        button->setFixedSize(31, 31);
        formatRow->addWidget(button);
        return button;
    };
    auto separator = [this, formatRow] {
        auto* line = new QFrame(m_formatBar);
        line->setObjectName(QStringLiteral("toolSeparator"));
        line->setFixedSize(1, 20);
        formatRow->addSpacing(5); formatRow->addWidget(line); formatRow->addSpacing(5);
    };
    auto* bodyButton = tool(QStringLiteral("正文"), "bodyButton", QStringLiteral("恢复正文样式"));
    bodyButton->setFixedWidth(48);
    separator();
    m_boldButton = tool("B", "boldButton", QStringLiteral("粗体 · Ctrl+B"), true);
    QFont bold("Segoe UI", 11); bold.setBold(true); m_boldButton->setFont(bold);
    m_italicButton = tool("I", "italicButton", QStringLiteral("斜体 · Ctrl+I"), true);
    QFont italic("Georgia", 12); italic.setItalic(true); m_italicButton->setFont(italic);
    m_underlineButton = tool("U", "underlineButton", QStringLiteral("下划线 · Ctrl+U"), true);
    QFont underline("Segoe UI", 11); underline.setUnderline(true); m_underlineButton->setFont(underline);
    separator();
    auto* headingButton = tool("H1", "headingButton", QStringLiteral("一级标题"));
    m_headingButton = headingButton;
    auto* headingMenu = new QMenu(headingButton);
    for (int level = 1; level <= 6; ++level) {
        auto* action = headingMenu->addAction(QStringLiteral("H%1  标题 %1").arg(level));
        action->setObjectName(QStringLiteral("headingLevel%1").arg(level));
        action->setProperty("noteWorkspaceAction", true);
        action->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+%1").arg(level)));
        addAction(action);
        connect(action, &QAction::triggered, this, [this, level] { m_editor->applyHeadingLevel(level); });
    }
    headingButton->setToolTip(QStringLiteral("分级标题 H1—H6 · Ctrl+Alt+1—6"));
    headingButton->setMenu(headingMenu);
    headingButton->setPopupMode(QToolButton::InstantPopup);
    auto* bulletButton = tool("", "bulletButton", QStringLiteral("项目符号列表"));
    setGlyph(bulletButton, Glyph::Bullet);
    auto* numberedButton = tool("", "numberedButton", QStringLiteral("编号列表"));
    setGlyph(numberedButton, Glyph::Numbered);
    separator();
    auto* colorButton = tool("A", "colorButton", QStringLiteral("文字颜色"));
    auto* imageButton = tool("", "imageButton", QStringLiteral("插入图片 · 可直接拖入或粘贴"));
    setGlyph(imageButton, Glyph::Image);
    auto* imageTools = tool(QStringLiteral("图像"), "imageToolsButton", QStringLiteral("图片缩放与排版"));
    setGlyph(imageTools, Glyph::ImageSize);
    m_imageToolsButton = imageTools;
    auto* imageMenu = new QMenu(imageTools);
    imageMenu->addAction(QStringLiteral("缩小图片"), this, [this] {
        if (!m_editor->scaleCurrentImage(0.8))
            setStatusMessage(QStringLiteral("请先点击正文中的图片"), true);
    });
    imageMenu->addAction(QStringLiteral("放大图片"), this, [this] {
        if (!m_editor->scaleCurrentImage(1.25))
            setStatusMessage(QStringLiteral("请先点击正文中的图片"), true);
    });
    imageMenu->addAction(QStringLiteral("调整图片大小…"), this, [this] { m_editor->showImageSizeDialog(); });
    imageMenu->addSeparator();
    imageMenu->addAction(QStringLiteral("图片靠左"), this, [this] { m_editor->applyAlignment(Qt::AlignLeft); });
    imageMenu->addAction(QStringLiteral("图片居中"), this, [this] { m_editor->applyAlignment(Qt::AlignHCenter); });
    imageMenu->addAction(QStringLiteral("图片靠右"), this, [this] { m_editor->applyAlignment(Qt::AlignRight); });
    imageTools->setMenu(imageMenu);
    imageTools->setPopupMode(QToolButton::InstantPopup);
    m_alignLeftButton = tool(QStringLiteral("左"), "alignLeftButton", QStringLiteral("靠左对齐"), true);
    m_alignCenterButton = tool(QStringLiteral("中"), "alignCenterButton", QStringLiteral("居中对齐"), true);
    m_alignRightButton = tool(QStringLiteral("右"), "alignRightButton", QStringLiteral("靠右对齐"), true);
    setGlyph(m_alignLeftButton, Glyph::AlignLeft);
    setGlyph(m_alignCenterButton, Glyph::AlignCenter);
    setGlyph(m_alignRightButton, Glyph::AlignRight);
    auto* moreFormat = tool("", "moreFormatButton", QStringLiteral("待办、引用、代码、链接与 Markdown"));
    setGlyph(moreFormat, Glyph::More);
    auto* moreMenu = new QMenu(moreFormat);
    auto* alignment = moreMenu->addMenu(QStringLiteral("段落对齐"));
    for (auto* control : {m_alignLeftButton, m_alignCenterButton, m_alignRightButton})
        alignment->addAction(control->toolTip(), control, &QToolButton::click);
    imageMenu->setTitle(QStringLiteral("图片缩放与排版"));
    moreMenu->addMenu(imageMenu);
    auto* overflowDivider = moreMenu->addSeparator();
    connect(moreMenu, &QMenu::aboutToShow, this, [=] {
        const bool overflow = imageTools->isHidden();
        imageMenu->menuAction()->setVisible(overflow);
        alignment->menuAction()->setVisible(overflow);
        overflowDivider->setVisible(overflow);
    });
    auto* selectionTodo = moreMenu->addAction(QStringLiteral("选中文段设置待办"));
    selectionTodo->setObjectName(QStringLiteral("selectionTodoAction"));
    selectionTodo->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")));
    selectionTodo->setProperty("noteWorkspaceAction", true);
    addAction(selectionTodo);
    connect(selectionTodo, &QAction::triggered, this, &MainWindow::setSelectionTodo);
    moreMenu->addAction(QStringLiteral("取消当前文段待办"), this, [this] { m_editor->clearSelectionTodo(); });
    moreMenu->addSeparator();
    moreMenu->addAction(QStringLiteral("引用"), this, [this] { m_editor->applyQuote(); });
    moreMenu->addAction(QStringLiteral("代码块"), this, [this] { m_editor->applyCodeBlock(); });
    moreMenu->addAction(QStringLiteral("删除线"), this, [this] {
        QTextCharFormat f; f.setFontStrikeOut(!m_editor->currentCharFormat().fontStrikeOut());
        m_editor->mergeCurrentCharFormat(f);
    });
    moreMenu->addAction(QStringLiteral("插入链接…"), this, [this] {
        QTextCursor cursor = m_editor->textCursor();
        bool ok = false;
        const QString url = NocturneDialogs::getText(this, QStringLiteral("插入链接"), QStringLiteral("链接地址"),
            QLineEdit::Normal, QStringLiteral("https://"), &ok);
        if (!ok || !QUrl(url).isValid()) return;
        QTextCharFormat f; f.setAnchor(true); f.setAnchorHref(url); f.setFontUnderline(true);
        if (cursor.hasSelection()) cursor.mergeCharFormat(f); else cursor.insertText(url, f);
        m_editor->setTextCursor(cursor);
    });
    moreMenu->addAction(QStringLiteral("按 Markdown 插入…"), this, &MainWindow::insertMarkdown);
    auto* formulaAction = moreMenu->addAction(QStringLiteral("插入 LaTeX 公式…"), this, [this] { m_editor->showFormulaDialog(); });
    formulaAction->setObjectName(QStringLiteral("insertFormulaAction"));
    auto* formulaButton = tool(QStringLiteral("∑"), "formulaButton", QStringLiteral("插入 LaTeX 公式"));
    connect(formulaButton, &QToolButton::clicked, formulaAction, &QAction::trigger);
    moreMenu->addAction(QStringLiteral("插入表格…"), this, [this] { m_editor->showTableDialog(); });
    moreMenu->addAction(QStringLiteral("选区转为表格"), this, [this] { m_editor->showSelectionToTable(); });
    moreFormat->setMenu(moreMenu); moreFormat->setPopupMode(QToolButton::InstantPopup);
    formatRow->addStretch();
    m_fontSizeCombo = new NocturneComboBox(m_formatBar);
    m_fontSizeCombo->setObjectName(QStringLiteral("fontSizeCombo"));
    m_fontSizeCombo->setAccessibleName(QStringLiteral("字号"));
    m_fontSizeCombo->setToolTip(QStringLiteral("字号（磅）"));
    m_fontSizeCombo->setEditable(true);
    m_fontSizeCombo->setInsertPolicy(QComboBox::NoInsert);
    m_fontSizeCombo->addItems({"10", "12", "14", "16", "20", "24", "32"});
    m_fontSizeCombo->setCurrentText("12");
    m_fontSizeCombo->setFixedSize(56,30);
    formatRow->insertWidget(1,m_fontSizeCombo);
    formatRow->addStretch();
    editorLayout->addWidget(m_formatBar);

    m_documentStack = new QStackedWidget(editorPane);
    m_documentStack->setObjectName(QStringLiteral("documentStack"));
    auto* writingHost = new QWidget(m_documentStack);
    auto* columnRow = new QHBoxLayout(writingHost);
    columnRow->setContentsMargins(0, 0, 0, 0);
    m_writingColumn = new QWidget(writingHost);
    m_writingColumn->setObjectName(QStringLiteral("writingColumn"));
    m_writingColumn->setMaximumWidth(profile().writingWidth);
    m_writingLayout = new QVBoxLayout(m_writingColumn);
    m_writingLayout->setContentsMargins(48, 42, 48, 16);
    m_writingLayout->setSpacing(6);
    m_titleEdit = new QLineEdit(m_writingColumn);
    m_titleEdit->setObjectName(QStringLiteral("titleEdit"));
    m_titleEdit->setAccessibleName(QStringLiteral("笔记标题"));
    m_titleEdit->setPlaceholderText(QStringLiteral("为这一页，起个名字"));
    m_titleEdit->setMinimumHeight(54);
    m_writingLayout->addWidget(m_titleEdit);
    m_noteMeta = new QLabel(m_writingColumn);
    m_noteMeta->setObjectName(QStringLiteral("noteMeta"));
    auto* details = new QHBoxLayout;
    details->setObjectName("noteDetails");
    m_noteMeta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    details->addWidget(m_noteMeta, 1);
    m_writingLayout->addLayout(details);
    auto* rule = new PageRule(m_writingColumn);
    rule->setObjectName("pageRule");
    m_writingLayout->addWidget(rule);
    m_editor = new NoteEditor(m_writingColumn);
    m_editor->setObjectName(QStringLiteral("noteEditor"));
    m_editor->setAccessibleName(QStringLiteral("笔记正文"));
    m_editor->setFrameShape(QFrame::NoFrame);
    m_editor->setFont(QFont(sansFamily(), 12));
    m_writingLayout->addWidget(m_editor, 1);
    columnRow->addStretch();
    columnRow->addWidget(m_writingColumn, 1);
    columnRow->addStretch();
    m_depthRuler = new DepthRuler(m_editor, writingHost);
    m_documentStack->addWidget(writingHost);

    auto* empty = new QWidget(m_documentStack);
    empty->setObjectName(QStringLiteral("emptyState"));
    auto* emptyLayout = new QVBoxLayout(empty);
    emptyLayout->setContentsMargins(40, 40, 40, 60);
    emptyLayout->setSpacing(18);
    emptyLayout->addStretch();
    emptyLayout->addWidget(new TonightMoon(empty),0,Qt::AlignHCenter);
    m_emptyHeading = new QLabel(QStringLiteral("新的灵感，还在路上"), empty);
    m_emptyHeading->setObjectName(QStringLiteral("emptyHeading"));
    m_emptyHeading->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_emptyHeading);
    m_emptyHint = new QLabel(empty);
    m_emptyHint->setObjectName(QStringLiteral("emptyHint"));
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setWordWrap(true);
    emptyLayout->addWidget(m_emptyHint);
    auto* emptyCreate = new QPushButton(QStringLiteral("写下第一句"), empty);
    emptyCreate->setObjectName(QStringLiteral("emptyCreateButton"));
    emptyCreate->setFixedWidth(140);
    emptyLayout->addWidget(emptyCreate, 0, Qt::AlignHCenter);
    emptyLayout->addStretch();
    m_documentStack->addWidget(empty);
    auto* documentRow = new QHBoxLayout; documentRow->setSpacing(0);
    documentRow->addWidget(m_documentStack, 1);
    m_outline = new DocumentOutline(m_editor, editorPane); documentRow->addWidget(m_outline);
    connect(m_outline, &DocumentOutline::headingsChanged, this, [this](int count) {
        m_outlineButton->setText(count ? QStringLiteral("大纲 · %1").arg(count) : QStringLiteral("大纲"));
    });
    connect(m_outline, &DocumentOutline::closeRequested, this, [this] {
        m_outlineRequested = false; QSettings().setValue(QStringLiteral("navigation/showOutline"), false);
        updateAdaptiveLayout();
    });
    editorLayout->addLayout(documentRow, 1);

    auto* footer = new QFrame(editorPane);
    footer->setObjectName(QStringLiteral("editorFooter"));
    footer->setFixedHeight(34);
    auto* footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(25, 0, 25, 0);
    m_saveStateLabel = new QLabel(QStringLiteral("已保存"), footer);
    m_saveStateLabel->setObjectName(QStringLiteral("saveState"));
    m_saveStateLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    footerRow->addWidget(m_saveStateLabel, 1);
    m_wordCountLabel = new QLabel(footer);
    m_wordCountLabel->setObjectName(QStringLiteral("wordCount"));
    footerRow->addWidget(m_wordCountLabel);
    footerRow->addSpacing(15);
    auto* focusHint = new QToolButton(footer);
    focusHint->setObjectName("footerFocusButton");
    focusHint->setToolTip(QStringLiteral("切换专注写作 · F11，Esc 返回"));
    connect(focusHint, &QToolButton::clicked, this, &MainWindow::toggleFocusMode);
    footerRow->addWidget(focusHint);
    editorLayout->addWidget(footer);
    m_catalogStack=new QStackedWidget(notesWorkspace);
    m_catalogStack->setObjectName("catalogStack");
    m_catalogStack->addWidget(editorPane);
    noteRow->addWidget(m_catalogStack, 1);

    m_todoPane = new NocturneGlassPanel(content);
    m_todoPane->setObjectName(QStringLiteral("todoPane"));
    m_todoPane->setFixedWidth(260);
    auto* todos = new QVBoxLayout(m_todoPane);
    todos->setContentsMargins(18, 16, 18, 16);
    todos->setSpacing(12);
    auto* todoHeading = new QHBoxLayout;
    auto* todoTitle = new QLabel(QStringLiteral("待办"), m_todoPane);
    todoTitle->setObjectName(QStringLiteral("panelTitle"));
    todoHeading->addWidget(todoTitle, 1);
    auto* closeTodo = new QToolButton(m_todoPane);
    closeTodo->setObjectName(QStringLiteral("closeTodoButton"));
    closeTodo->setToolTip(QStringLiteral("收起待办"));
    setGlyph(closeTodo, Glyph::Close);
    todoHeading->addWidget(closeTodo);
    todos->addLayout(todoHeading);
    m_todoSummaryLabel = new QLabel(m_todoPane);
    m_todoSummaryLabel->setObjectName(QStringLiteral("todoSummary"));
    todos->addWidget(m_todoSummaryLabel);
    m_todoProgress = new QProgressBar(m_todoPane);
    m_todoProgress->setObjectName(QStringLiteral("todoProgress"));
    m_todoProgress->setTextVisible(false);
    m_todoProgress->setFixedHeight(3);
    todos->addWidget(m_todoProgress);
    m_todoList = new QListWidget(m_todoPane);
    m_todoList->setObjectName(QStringLiteral("todoList"));
    m_todoList->setAccessibleName(QStringLiteral("待办列表"));
    m_todoList->setFrameShape(QFrame::NoFrame);
    m_todoList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_todoList->setMouseTracking(true);
    m_todoList->setItemDelegate(new NocturneTodoDelegate(m_todoList));
    todos->addWidget(m_todoList, 1);
    auto* todoInputRow = new QHBoxLayout;
    todoInputRow->setSpacing(8);
    m_todoInput = new QLineEdit(m_todoPane);
    m_todoInput->setObjectName(QStringLiteral("todoInput"));
    m_todoInput->setAccessibleName(QStringLiteral("添加待办"));
    m_todoInput->setPlaceholderText(QStringLiteral("添加待办…"));
    m_todoInput->setMinimumHeight(36);
    auto* addTodo = new QPushButton(m_todoPane);
    addTodo->setObjectName(QStringLiteral("roundButton"));
    addTodo->setProperty("iconTone", QStringLiteral("primary"));
    addTodo->setToolTip(QStringLiteral("添加待办 · Enter"));
    addTodo->setAccessibleName(QStringLiteral("添加待办"));
    addTodo->setFixedSize(36, 36);
    setGlyph(addTodo, Glyph::Plus);
    todoInputRow->addWidget(m_todoInput, 1);
    todoInputRow->addWidget(addTodo);
    todos->addLayout(todoInputRow);
    auto* clearTodo = new QPushButton(QStringLiteral("  清理已完成"), m_todoPane);
    clearTodo->setObjectName(QStringLiteral("quietButton"));
    setGlyph(clearTodo, Glyph::Trash);
    todos->addWidget(clearTodo);
    noteRow->addWidget(m_todoPane);
    shell->addWidget(content, 1);
    setCentralWidget(central);

    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(kAutoSaveDelayMs);
    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(kSearchDelayMs);
    connect(headingButton, &QToolButton::clicked, this, &MainWindow::applyHeading);
    connect(bodyButton, &QToolButton::clicked, this, &MainWindow::applyBodyStyle);
    connect(bulletButton, &QToolButton::clicked, this, [this] { toggleList(false); });
    connect(numberedButton, &QToolButton::clicked, this, [this] { toggleList(true); });
    connect(colorButton, &QToolButton::clicked, this, &MainWindow::pickTextColor);
    connect(imageButton, &QToolButton::clicked, this, &MainWindow::chooseImages);
    connect(m_alignLeftButton, &QToolButton::clicked, this, [this] { m_editor->applyAlignment(Qt::AlignLeft); });
    connect(m_alignCenterButton, &QToolButton::clicked, this, [this] { m_editor->applyAlignment(Qt::AlignHCenter); });
    connect(m_alignRightButton, &QToolButton::clicked, this, [this] { m_editor->applyAlignment(Qt::AlignRight); });
    connect(addTodo, &QPushButton::clicked, this, &MainWindow::addTodo);
    connect(clearTodo, &QPushButton::clicked, this, &MainWindow::clearCompletedTodos);
    connect(minimize, &QToolButton::clicked, this, &MainWindow::showMinimized);
    connect(m_maximizeButton, &QToolButton::clicked, this, &MainWindow::toggleMaximized);
    connect(close, &QToolButton::clicked, this, &MainWindow::close);
    connect(collect, &QToolButton::clicked, this, &MainWindow::collectStickies);
    connect(m_focusButton, &QToolButton::clicked, this, &MainWindow::toggleFocusMode);
    connect(m_todoToggleButton, &QToolButton::clicked, this, &MainWindow::toggleTodoPanel);
    connect(m_railTodoButton, &QToolButton::clicked, this, &MainWindow::toggleTodoPanel);
    connect(closeTodo, &QToolButton::clicked, this, &MainWindow::toggleTodoPanel);
    connect(emptyCreate, &QPushButton::clicked, this, &MainWindow::createNote);
    connect(m_openStickyButton, &QToolButton::clicked, this, [this] { openSticky(m_currentNoteId); });
    connect(libraryButton, &QToolButton::clicked, this, [this, libraryButton] {
        if (!showNotes()) return;
        libraryButton->setChecked(true);
        m_focusMode = false;
        m_searchRevealed = !profile().directory;
        m_narrowTodoOverride = false;
        updateAdaptiveLayout();
        m_noteList->setFocus();
    });
    auto* searchShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this);
    auto focusBody = [this] {
        if (m_currentNoteId > 0 && m_bodyStack->currentWidget())
            m_bodyStack->currentWidget()->setFocus(Qt::ShortcutFocusReason);
    };
    connect(m_titleEdit, &QLineEdit::returnPressed, this, focusBody);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this, focusBody] {
        if (m_searchTimer->isActive())
            refreshNotes(m_currentNoteId, NotebookTree::Refresh::Search);
        if (!m_noteList->count() || hasPendingEdit()) return;
        if (m_graphActive)
            openNoteById(m_noteList->item(0)->data(Qt::UserRole).toLongLong());
        if (m_searchRevealed) {
            m_searchRevealed = false;
            updateAdaptiveLayout();
        }
        focusBody();
    });
    connect(searchShortcut, &QShortcut::activated, this, [this] {
        if (m_styleLibrary && m_workspaceStack->currentWidget() == m_styleLibrary) {
            auto* search = m_styleLibrary->findChild<QLineEdit*>("styleProjectSearch");
            search->setFocus(); search->selectAll(); return;
        }
        revealSearch();
    });
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escape, &QShortcut::activated, this, [this, focusBody] {
        if (homeActive()) showNotes();
        else if (m_focusMode) toggleFocusMode();
        else if (m_searchEdit->hasFocus()) {
            m_searchEdit->clear();
            if (m_searchTimer->isActive()) refreshNotes(m_currentNoteId, NotebookTree::Refresh::Reveal);
            m_searchRevealed = false;
            updateAdaptiveLayout();
            focusBody();
        }
    });
    updateWindowChrome();
    auto* skyClock = new QTimer(this);
    skyClock->setObjectName("skyClock");
    skyClock->setInterval(5 * 60 * 1000);
    connect(skyClock, &QTimer::timeout, this, [this] { if (isVisible() && !isMinimized()) updateSky(); });
    skyClock->start();
}

void MainWindow::revealSearch()
{
    if (!showNotes()) return;
    m_searchRevealed = !NocturneUi::profile().directory;
    m_focusMode = false;
    m_narrowTodoOverride = false;
    updateAdaptiveLayout();
    m_searchEdit->setFocus();
    m_searchEdit->selectAll();
}

void MainWindow::buildMenus()
{
    auto* appearanceMenu = new QMenu(QStringLiteral("外观"), this);
    appearanceMenu->setObjectName(QStringLiteral("appearanceMenu"));
    auto* customize = appearanceMenu->addAction(QStringLiteral("自定义外观…"), this, &MainWindow::showAppearance);
    customize->setObjectName("appearanceSettingsAction");
    customize->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    addAction(customize);
    appearanceMenu->addSection(QStringLiteral("布局"));
    auto* layoutGroup = new QActionGroup(this);
    for (const auto& id : NocturneUi::layoutIds()) {
        auto* action = appearanceMenu->addAction(NocturneUi::layoutTitle(id));
        action->setObjectName("layout_" + id);
        action->setData(id);
        action->setCheckable(true);
        layoutGroup->addAction(action);
        m_layoutActions.append(action);
        connect(action, &QAction::triggered, this, [this, id] { chooseLayout(id); });
    }
    appearanceMenu->addSection(QStringLiteral("配色"));
    m_themeGroup = new QActionGroup(this);
    m_appearanceMenu = appearanceMenu;
    rebuildThemeMenu();
    auto* settingsMenu = new QMenu(this);
    settingsMenu->addMenu(appearanceMenu);
    m_focusAction = settingsMenu->addAction(QStringLiteral("专注写作"));
    m_focusAction->setObjectName(QStringLiteral("focusAction"));
    m_focusAction->setCheckable(true);
    m_focusAction->setShortcut(QKeySequence(Qt::Key_F11));
    addAction(m_focusAction);
    connect(m_focusAction, &QAction::triggered, this, &MainWindow::toggleFocusMode);
    settingsMenu->addSeparator();
    settingsMenu->addAction(QStringLiteral("唤笺快捷键…"), this, &MainWindow::configureGlobalHotkey);
    settingsMenu->addAction(QStringLiteral("立即备份本地资料"), this, [this] { startBackup(false); });
    settingsMenu->addAction(QStringLiteral("打开备份目录"), this, &MainWindow::openBackupDirectory);
    auto* spaceAction = settingsMenu->addAction(QStringLiteral("存储空间…"), this, &MainWindow::showStorageSpace);
    spaceAction->setObjectName("storageSpaceAction");
    settingsMenu->addAction(QStringLiteral("资料目录与迁移…"), this, &MainWindow::showStorageSettings);
    m_settingsMenu = settingsMenu; // read by the command panel; the helm shows QuickPanel

    auto* fileMenu = m_appMenuBar->addMenu(QStringLiteral("文件(&F)"));
    QAction* newAction = fileMenu->addAction(QStringLiteral("新建笔记"));
    newAction->setShortcut(QKeySequence::New);
    QAction* importAction = fileMenu->addAction(QStringLiteral("导入文档…"));
    QAction* importFolderAction = fileMenu->addAction(QStringLiteral("导入文件夹…"));
    importFolderAction->setObjectName(QStringLiteral("importFolderAction"));
    importAction->setObjectName(QStringLiteral("importFilesAction"));
    connect(importFolderAction, &QAction::triggered, this, &MainWindow::importFolder);
    importAction->setShortcut(QKeySequence::Open);
    QAction* exportAction = fileMenu->addAction(QStringLiteral("导出当前笔记…"));
    exportAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    fileMenu->addSeparator();
    QAction* backupAction = fileMenu->addAction(QStringLiteral("立即备份本地资料"));
    backupAction->setObjectName(QStringLiteral("manualBackupAction"));
    QAction* openBackupAction = fileMenu->addAction(QStringLiteral("打开备份目录"));
    fileMenu->addAction(spaceAction);
    fileMenu->addAction(QStringLiteral("打开当前资料目录"), this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_database->dataDirectory()));
    });
    openBackupAction->setObjectName(QStringLiteral("openBackupDirectoryAction"));
    auto* storageAction = fileMenu->addAction(QStringLiteral("资料目录与迁移…"), this, &MainWindow::showStorageSettings);
    storageAction->setObjectName("storageSettingsAction");
    fileMenu->addSeparator();
    QAction* renameAction = fileMenu->addAction(QStringLiteral("重命名当前笔记"));
    renameAction->setShortcut(QKeySequence(Qt::Key_F2));
    QAction* deleteAction = fileMenu->addAction(QStringLiteral("移到回收站"));
    deleteAction->setObjectName("deleteNoteAction");
    deleteAction->setShortcut(QKeySequence::Delete);
    auto* recoveryAction=fileMenu->addAction(QStringLiteral("恢复中心…"),this,&MainWindow::showRecovery);recoveryAction->setObjectName("recoveryAction");
    fileMenu->addSeparator();
    QAction* quitAction = fileMenu->addAction(QStringLiteral("退出夜航"));
    quitAction->setObjectName("quitApplicationAction");

    auto* editMenu=m_appMenuBar->addMenu(QStringLiteral("编辑(&E)"));
    editMenu->addAction(findChild<QAction*>("findNoteAction"));editMenu->addAction(findChild<QAction*>("replaceNoteAction"));
    auto* historyAction=editMenu->addAction(QStringLiteral("航迹 · 修改记录…"),this,&MainWindow::showHistory);historyAction->setObjectName("historyAction");
    editMenu->addAction(QStringLiteral("选段生成便签"),this,&MainWindow::captureSelection);
    auto* insertMenu = m_appMenuBar->addMenu(QStringLiteral("插入(&I)"));
    auto* voice=insertMenu->addAction(QStringLiteral("语音输入与转写…"),this,&MainWindow::showVoiceInput);voice->setObjectName("voiceInputAction");voice->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")));
    QAction* imageAction = insertMenu->addAction(QStringLiteral("图片…"));
    insertMenu->addAction(QStringLiteral("表格…"), m_editor, &NoteEditor::showTableDialog);
    insertMenu->addAction(QStringLiteral("LaTeX 公式…"), m_editor, &NoteEditor::showFormulaDialog);
    insertMenu->addAction(m_convertMathAction);
    insertMenu->addAction(QStringLiteral("选区转为表格"), m_editor, &NoteEditor::showSelectionToTable);
    imageAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")));
    QAction* stickyAction = insertMenu->addAction(QStringLiteral("新建桌面便签"));
    stickyAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));

    auto* manageMenu = m_appMenuBar->addMenu(QStringLiteral("管理(&M)"));
    NocturneUi::menuCaption(manageMenu, QStringLiteral("去往"));
    auto* homeAction = manageMenu->addAction(QStringLiteral("今夜 · 星空与近航"), this, &MainWindow::showHome);
    homeAction->setObjectName("homeAction");
    homeAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+H")));
    NocturneUi::setGlyph(homeAction, NocturneUi::Glyph::Moon);
    auto* stylesAction=manageMenu->addAction(QStringLiteral("网页资料库 · 网页与素材…"),this,&MainWindow::showStyleLibrary);
    stylesAction->setObjectName("styleLibraryAction");
    auto* memoryAction=manageMenu->addAction(QStringLiteral("AI 资料库 · 项目航图…"),this,&MainWindow::showMemoryLibrary);
    memoryAction->setObjectName("memoryLibraryAction");
    NocturneUi::menuCaption(manageMenu, QStringLiteral("往来"));
    auto* aiAction=manageMenu->addAction(QStringLiteral("AI 交接与 MCP…"),this,&MainWindow::showAiHandoff);aiAction->setObjectName("aiHandoffAction");
    auto* templates=manageMenu->addAction(QStringLiteral("笔记模板…"),this,&MainWindow::showTemplates);templates->setObjectName("templatesAction");
    auto* sourceRefresh=manageMenu->addAction(QStringLiteral("刷新外部目录"),this,&MainWindow::refreshLinkedFolders);sourceRefresh->setObjectName("refreshSourcesAction");
    auto* refreshReport=manageMenu->addAction(QStringLiteral("查看最近刷新明细…"),this,&MainWindow::showRefreshChanges);
    refreshReport->setObjectName("refreshChangesAction");refreshReport->setEnabled(false);
    QAction* collectAction = manageMenu->addAction(QStringLiteral("收舟入册…"));
    collectAction->setObjectName(QStringLiteral("collectStickiesAction"));
    collectAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+B")));
    QAction* hotkeyAction = manageMenu->addAction(QStringLiteral("唤笺快捷键…"));
    hotkeyAction->setObjectName(QStringLiteral("hotkeySettingsAction"));
    NocturneUi::menuCaption(manageMenu, QStringLiteral("分组"));
    QAction* newFolderAction = manageMenu->addAction(QStringLiteral("新建分组…"));
    newFolderAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+G")));
    QAction* renameFolderAction = manageMenu->addAction(QStringLiteral("重命名当前分组…"));
    QAction* deleteFolderAction = manageMenu->addAction(QStringLiteral("删除当前分组…"));

    auto* helpMenu = m_appMenuBar->addMenu(QStringLiteral("帮助(&H)"));
    auto* commandAction = helpMenu->addAction(QStringLiteral("航令 · 搜索笔记或命令…"), this, &MainWindow::showCommandPalette);
    commandAction->setObjectName("commandPaletteAction");
    commandAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+P")));
    QAction* shortcutHelp = helpMenu->addAction(QStringLiteral("快捷键说明"));
    connect(shortcutHelp, &QAction::triggered, this, [this] {
        NocturneDialogs::information(this,
                                 QStringLiteral("夜航快捷键"),
                                 QStringLiteral("%1　全局新建桌面便签\n"
                                                "Ctrl+Shift+N　窗口内新建桌面便签\n"
                                                "Ctrl+N　　　新建笔记\n"
                                                "Ctrl+P　　　航令，搜索笔记或执行任何命令\n"
                                                "Ctrl+K　　　搜索笔记，回车打开结果\n"
                                                "Ctrl+Shift+H　今夜星空与近航\n"
                                                "标题回车　　进入正文\n"
                                                "F11 / Esc　　进入 / 退出专注\n"
                                                "Ctrl+O　　　导入文档\n"
                                                "Ctrl+Shift+I　插入图片\n"
                                                "Ctrl+Shift+B　收舟入册\n"
                                                "Ctrl+Shift+G　新建分组\n"
                                                "F2　　　　　重命名当前笔记\n"
                                                "Ctrl+B / I / U　文字格式\n"
                                                "Ctrl+Shift+S　导出当前笔记")
                                     .arg(globalHotkeyText()));
    });
    QAction* backupHelp = helpMenu->addAction(QStringLiteral("备份与恢复说明"));
    connect(backupHelp, &QAction::triggered, this, [this] {
        NocturneDialogs::information(
            this,
            QStringLiteral("夜航备份与恢复"),
            QStringLiteral("自动备份每天最多一次，保留最近 %1 份。手动备份时保留最近 %2 份手动及更新备份。程序更新前只新增备份，不清理旧档。\n\n"
                           "每份备份包含数据库、清单，以及已有的附件与文档、网页副本。仅关联的外部原件需另行保存。\n\n"
                           "在“文件 → 恢复中心”选取备份中的 notebook.sqlite3 可恢复单篇笔记。"
                           "在“文件 → 存储空间”可查看占用并尝试无损压缩。")
                .arg(BackupManager::AutomaticRetention).arg(BackupManager::ManualRetention));
    });

    connect(newAction, &QAction::triggered, this, &MainWindow::createNote);
    connect(importAction, &QAction::triggered, this, &MainWindow::importDocument);
    connect(exportAction, &QAction::triggered, this, &MainWindow::exportDocument);
    connect(backupAction, &QAction::triggered, this, [this] { startBackup(false); });
    connect(openBackupAction, &QAction::triggered, this, &MainWindow::openBackupDirectory);
    connect(renameAction, &QAction::triggered, this, &MainWindow::renameCurrentNote);
    connect(deleteAction, &QAction::triggered, this, &MainWindow::deleteCurrentNote);
    connect(quitAction, &QAction::triggered, this, &MainWindow::requestQuit);
    connect(imageAction, &QAction::triggered, this, &MainWindow::chooseImages);
    connect(stickyAction, &QAction::triggered, this, &MainWindow::summonSticky);
    connect(collectAction, &QAction::triggered, this, &MainWindow::collectStickies);
    connect(hotkeyAction, &QAction::triggered, this, &MainWindow::configureGlobalHotkey);
    connect(newFolderAction, &QAction::triggered, this, &MainWindow::createFolder);
    for (auto* action : editMenu->actions()) action->setProperty("noteWorkspaceAction", true);
    for (auto* action : insertMenu->actions())
        if (action != stickyAction) action->setProperty("noteWorkspaceAction", true);
    for (auto* action : { exportAction, renameAction, deleteAction, newFolderAction })
        action->setProperty("noteWorkspaceAction", true);
    connect(renameFolderAction, &QAction::triggered, this, &MainWindow::renameSelectedFolder);
    connect(deleteFolderAction, &QAction::triggered, this, &MainWindow::deleteSelectedFolder);
    for (auto* action : m_appMenuBar->actions())
        if (action->menu()) NocturneUi::dressMenu(action->menu());
    NocturneUi::dressMenu(settingsMenu);
}

void MainWindow::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_trayIcon = new QSystemTrayIcon(NocturneBrand::appIcon(), this);
    m_trayIcon->setToolTip(QStringLiteral("夜航 · Nocturne · %1 新建桌面便签")
                               .arg(globalHotkeyText()));
    m_trayMenu = new QMenu(this);
    m_trayMenu->setObjectName(QStringLiteral("trayMenu"));
    QAction* openAction = m_trayMenu->addAction(QStringLiteral("打开夜航"));
    m_trayStickyAction = m_trayMenu->addAction(
        QStringLiteral("新建桌面便签　%1").arg(globalHotkeyText()));
    m_trayStickyAction->setObjectName(QStringLiteral("trayStickyAction"));
    m_trayMenu->addSeparator();
    QAction* quitAction = m_trayMenu->addAction(QStringLiteral("退出"));
    NocturneUi::dressMenu(m_trayMenu);
    m_trayIcon->setContextMenu(m_trayMenu);

    connect(openAction, &QAction::triggered, this, &MainWindow::showMainWindow);
    connect(m_trayStickyAction, &QAction::triggered, this, &MainWindow::summonSticky);
    connect(quitAction, &QAction::triggered, this, &MainWindow::requestQuit);
    connect(m_trayIcon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    showMainWindow();
            });
    m_trayIcon->show();
}

QString MainWindow::globalHotkeyText() const
{
    const QKeySequence sequence = m_globalHotkey
        ? m_globalHotkey->sequence()
        : GlobalHotkey::defaultSequence();
    return GlobalHotkey::displayText(sequence);
}

void MainWindow::updateGlobalHotkeyPresentation()
{
    const QString hotkey = globalHotkeyText();
    if (m_stickyButton) {
        m_stickyButton->setToolTip(
            QStringLiteral("全局快捷键：%1").arg(hotkey));
    }
    if (m_trayStickyAction) {
        m_trayStickyAction->setText(
            QStringLiteral("新建桌面便签　%1").arg(hotkey));
    }
    if (m_trayIcon) {
        m_trayIcon->setToolTip(
            QStringLiteral("夜航 · Nocturne · %1 新建桌面便签").arg(hotkey));
    }
}

void MainWindow::applyTheme()
{
    const QScopedValueRollback<bool> styling(m_loadingNote, true);
    // Layout-only previews do not invalidate formula caches or rehighlight long documents.
    const bool recolor = m_editorTheme != NocturneUi::theme().id;
    if (recolor) NocturneUi::applyPalette();
    const auto styleSheet = NocturneUi::styleSheet();
    if (qApp->styleSheet() != styleSheet)
        qApp->setStyleSheet(styleSheet);
    if (recolor) qApp->setFont(QFont(NocturneUi::sansFamily(), 10));
    for (QWidget* window : QApplication::topLevelWidgets()) {
        if (recolor) NocturneUi::refreshIcons(window);
        window->update();
    }
    if (m_editor && recolor) {
        // Theme changes only repaint; never mark an existing note dirty.
        const QSignalBlocker blocker(m_editor);
        m_editor->refreshTheme();
        m_editorTheme = NocturneUi::theme().id;
    }
    updateWindowChrome();
    if (m_noteList) m_noteList->refreshTheme();
    if (m_todoList) m_todoList->doItemsLayout();
    for (QAction* action : m_themeActions)
        action->setChecked(action->data().toString() == NocturneUi::theme().id);
    for (QAction* action : m_layoutActions)
        action->setChecked(action->data().toString() == NocturneUi::profile().id);
    updateAdaptiveLayout();
    updateSky();
}

QStringList MainWindow::loadThemeFiles()
{
    const auto files = NocturneUi::readThemeFiles(m_database->dataDirectory());
    NocturneUi::setCustomThemes(files.themes);
    QPixmapCache::clear();
    m_editorTheme.clear(); // the same file may now hold different colours
    if (m_appearanceMenu) rebuildThemeMenu();
    return files.problems;
}

void MainWindow::rebuildThemeMenu()
{
    qDeleteAll(m_themeActions);
    m_themeActions.clear();
    for (const auto& palette : NocturneUi::availableThemes()) {
        QAction* action = m_appearanceMenu->addAction(palette.name);
        action->setObjectName(QStringLiteral("theme_%1").arg(palette.id));
        action->setData(palette.id);
        action->setCheckable(true);
        action->setChecked(palette.id == NocturneUi::theme().id);
        m_themeGroup->addAction(action);
        m_themeActions.append(action);
        connect(action, &QAction::triggered, this, [this, id = palette.id] { chooseTheme(id); });
    }
}

void MainWindow::chooseTheme(const QString& id)
{
    if (NocturneUi::theme().id == id) return;
    NocturneUi::setTheme(id);
    QSettings().setValue(QStringLiteral("appearance/theme"), NocturneUi::theme().id);
    applyTheme();
}

void MainWindow::toggleFocusMode()
{
    m_focusMode = !m_focusMode;
    updateAdaptiveLayout();
    if (m_workspaceStack->currentIndex() == 0 && m_bodyStack->currentWidget())
        m_bodyStack->currentWidget()->setFocus();
}

void MainWindow::toggleTodoPanel()
{
    if (!showNotes()) return;
    if (m_focusMode) m_focusMode = false;
    const bool opening = !m_todoPane->isVisible();
    if (NocturneUi::profile().id == "reading") {
        m_readingTodos = opening;
    } else {
        m_todoRequested = opening;
        QSettings().setValue(QStringLiteral("appearance/showTodos"), opening);
    }
    m_narrowTodoOverride = opening && width() < 1200;
    updateAdaptiveLayout();
    if (opening) m_todoInput->setFocus();
}

void MainWindow::updateAdaptiveLayout()
{
    if (!m_navigation || !m_todoPane || !m_formatBar) return;
    const auto& p = NocturneUi::profile();
    const bool reading = p.id == "reading";
    const bool desk = p.id == "desk";
    const bool narrow = width() < 1200;
    const bool writingFocus = m_focusMode && m_workspaceStack->currentIndex() == 0 && !m_graphActive;
    if (auto* header = findChild<QFrame*>("documentHeader"))
        header->setVisible(!writingFocus);
    if (m_metadataButton) m_metadataButton->setVisible(!writingFocus);
    if (auto* focusHint = findChild<QToolButton*>("footerFocusButton"))
        focusHint->setText(writingFocus ? QStringLiteral("退出专注  Esc") : QStringLiteral("专注  F11"));
    const bool showTodo = m_workspaceStack->currentIndex() == 0 && !m_focusMode && !m_graphActive
        && (reading ? m_readingTodos : m_todoRequested) && (!narrow || m_narrowTodoOverride)
        && (!m_outlineRequested || width() >= 1500);
    if (m_outline) m_outline->setVisible(m_outlineRequested && m_currentNoteId > 0
                                        && !(m_linkedSource && m_linkedSource->sourceKind=="pdf"));
    if (m_outlineButton) m_outlineButton->setChecked(m_outlineRequested);
    m_navigation->setFixedWidth(width() < 1080 ? 242 : p.navigationWidth);
    auto* filters = m_navigation->findChild<QWidget*>("metadataFilterBar");
    const int reserve = (filters && !filters->isHidden()) ? 680 : 554;
    const int available = qMin(height() - reserve, qRound(m_navigation->width() * .72));
    const int scenery = p.landscape > 0 && available >= 82 ? available : 0;
    const int inset = p.compact || m_navigation->width() < 260 ? 10 : 16;
    m_navigation->layout()->setContentsMargins(inset, p.compact ? 10 : 18, inset, scenery + 12);
    m_navigation->layout()->setSpacing(p.compact ? 5 : 9);
    if (m_styleLibrary) {
        m_styleLibrary->setNavigationWidth(m_navigation->width());
        m_styleLibrary->setNavigationVisible(!m_focusMode);
    }
    const bool navigation = !m_focusMode && (p.directory || m_searchRevealed || m_graphActive)
        && !(narrow && showTodo);
    const bool railVisible = !writingFocus && (!reading || navigation || m_workspaceStack->currentIndex()!=0);
    if (auto* rail = findChild<QFrame*>("toolRail"))
        rail->setVisible(railVisible);
    m_navigation->setVisible(navigation);
    // The sea view belongs to the hull, so it runs under the rail as well.
    static_cast<NocturneBackdrop*>(centralWidget())->setScene(
        navigation && m_workspaceStack->currentIndex() == 0 ? (railVisible ? 56 : 0) + m_navigation->width() : 0,
        navigation && m_workspaceStack->currentIndex() == 0 ? scenery : 0, p.landscape);
    findChild<QFrame*>("workspaceContent")->layout()->setContentsMargins(railVisible || navigation ? 0 : 8, 0, showTodo ? 0 : 8, 8);
    if (m_depthRuler) m_depthRuler->setAllowed(!m_outline || !m_outline->isVisibleTo(m_outline->parentWidget()));
    m_directorySwitch->setChecked(navigation);
    const int editorWidth = width() - (railVisible ? 56 : 0) - (navigation ? m_navigation->width() : 0)
        - (showTodo ? m_todoPane->width() : 8);
    const bool compactTools = editorWidth < 678;
    for (auto* button : {m_focusButton, m_outlineButton, m_todoToggleButton, m_openStickyButton})
        button->setToolButtonStyle(compactTools || reading ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    m_noteFolderCombo->setFixedWidth(compactTools ? 110 : 145);
    if (auto* convert = findChild<QToolButton*>("convertAllMathButton"))
        convert->setVisible(!compactTools);
    if (auto* formulaButton = findChild<QToolButton*>("formulaButton"))
        formulaButton->setVisible(editorWidth >= 700);
    if (auto* images = findChild<QToolButton*>("imageToolsButton"))
        images->setVisible(!compactTools);
    for (auto* button : {m_alignLeftButton, m_alignCenterButton, m_alignRightButton})
        button->setVisible(!compactTools);
    m_todoPane->setVisible(showTodo);
    auto* layout = qobject_cast<QVBoxLayout*>(m_formatBar->parentWidget()->layout());
    const int index = desk ? 1 : 2;
    if (layout->indexOf(m_formatBar) != index) {
        layout->removeWidget(m_formatBar);
        layout->insertWidget(index, m_formatBar, 0, desk ? Qt::Alignment() : Qt::AlignHCenter);
    }
    m_formatSwitch->setChecked(p.formatting);
    m_formatBar->setVisible(!m_focusMode && p.formatting && m_formatBar->isEnabled());
    const QSignalBlocker focusBlocker(m_focusButton);
    const QSignalBlocker todoBlocker(m_todoToggleButton);
    const QSignalBlocker railBlocker(m_railTodoButton);
    m_focusButton->setChecked(m_focusMode);
    m_focusButton->setText(m_focusMode ? QStringLiteral("退出专注") : QStringLiteral("专注"));
    m_todoToggleButton->setChecked(showTodo);
    m_railTodoButton->setChecked(showTodo);
    if (m_focusAction) {
        const QSignalBlocker blocker(m_focusAction);
        m_focusAction->setChecked(m_focusMode);
    }
    if (m_writingLayout) {
        m_writingColumn->setMaximumWidth(p.writingWidth);
        const int margin = editorWidth < 680 || p.compact ? 28 : 54;
        const int top = height() < 720 ? 16 : reading || m_focusMode ? 64 : p.compact ? 18 : 38;
        m_writingLayout->setContentsMargins(margin, top, margin, 12);
        m_writingLayout->setSpacing(p.compact ? 3 : 6);
        m_titleEdit->setAlignment(reading ? Qt::AlignHCenter : Qt::AlignLeft);
        m_titleEdit->setMinimumHeight(p.compact ? 42 : 54);
        alignNoteDetails();
        if (auto* rule = m_writingColumn->findChild<QWidget*>("pageRule")) {
            rule->setFixedHeight(p.compact ? 7 : reading ? 28 : 20);
            rule->update();
        }
    }
}

void MainWindow::alignNoteDetails()
{
    const bool center = NocturneUi::profile().id == "reading";
    const int left = center && m_metadataButton && !m_metadataButton->isHidden()
        ? m_metadataButton->sizeHint().width()+6 : 0;
    m_noteMeta->setContentsMargins(left,0,0,0);
    m_noteMeta->setAlignment((center ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter);
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    updateAdaptiveLayout();
}

void MainWindow::updateWordCount()
{
    if (m_linkedSource && m_linkedSource->sourceKind == "pdf") {
        m_wordCountLabel->setText(QStringLiteral("PDF · 只读"));
        return;
    }
    const auto* document = m_bodyStack->currentWidget() == m_sourceEditor
        ? m_sourceEditor->document() : m_editor->document();
    m_wordCountLabel->setText(m_currentNoteId > 0
        ? QStringLiteral("%1 字符").arg(qMax(0, document->characterCount() - 1))
        : QString());
}

void MainWindow::updateDocumentInfo()
{
    updateMetadataButton();
    if (!m_editor || !m_noteMeta) return;
    alignNoteDetails();
    const bool exists = m_currentNoteId > 0;
    const bool pdf=m_linkedSource&&m_linkedSource->sourceKind=="pdf";
    m_outlineButton->setEnabled(exists&&!pdf);
    m_convertMathAction->setEnabled(exists && m_workspaceStack->currentIndex() == 0
        && m_currentNoteKind != QStringLiteral("sticky")&&!pdf);
    m_outline->setVisible(exists && m_outlineRequested&&!pdf);
    updateWordCount();
    if (auto* rule = static_cast<PageRule*>(m_writingColumn->findChild<QWidget*>("pageRule")))
        rule->setNight(exists ? m_currentCreatedAt : QDateTime());
    m_noteMeta->setText(exists
        ? QStringLiteral("%1  ·  %2").arg(
            m_currentCreatedAt.toLocalTime().toString(QStringLiteral("yyyy年M月d日")),
            m_noteFolderCombo->currentText())
        : QString());
    m_openStickyButton->setVisible(exists && m_currentNoteKind == QStringLiteral("sticky"));
    if(auto* find=findChild<QAction*>("findNoteAction"))find->setEnabled(exists&&!pdf);
    if(auto* replace=findChild<QAction*>("replaceNoteAction"))replace->setEnabled(exists&&!pdf);
    const bool rich = exists && m_currentNoteKind != QStringLiteral("sticky") && !m_linkedSource;
    m_formatSwitch->setEnabled(rich);
    m_formatBar->setEnabled(rich);
    m_formatBar->setVisible(rich && !m_focusMode && NocturneUi::profile().formatting);
    if(m_sourceBar)m_sourceBar->setVisible(exists && m_linkedSource.has_value());
    m_noteFolderCombo->setEnabled(exists);
    m_documentStack->setCurrentIndex(exists ? 0 : 1);
    if (!exists) {
        const bool searching = !m_searchEdit->text().trimmed().isEmpty();
        const bool filtered=m_metadataFilter.active()||m_viewMode!="all";
        m_emptyHeading->setText(filtered?QStringLiteral("当前筛选下暂无笔记"):searching ? QStringLiteral("暂未找到这段文字") : QStringLiteral("新的灵感，还在路上"));
        m_emptyHint->setText(filtered?QStringLiteral("可以切换全部阶段、全部用途，或调整目录和关键词。"):searching ? QStringLiteral("试试更短的关键词，或清空搜索看看其他笔记。")
                                       : QStringLiteral("这里还是空白。写下第一句，让念头在此靠岸。"));
        m_saveStateLabel->setText(searching||filtered ? QStringLiteral("没有匹配的笔记") : QStringLiteral("准备好，开始记录"));
    }
}


void MainWindow::connectSignals()
{
    connect(m_noteList, &NotebookTree::filesDropped, this, &MainWindow::runImport);
    connect(m_editor, &NoteEditor::filesImportRequested, this, [this](const QStringList& paths) { runImport(paths); });
    connect(m_editor, &NoteEditor::selectionTodoRequested, this, &MainWindow::setSelectionTodo);
    connect(m_editor, &NoteEditor::todoActivated, this, [this](const QString& anchor) {
        for (const auto& todo : m_database->listTodos()) {
            if (todo.noteId == m_currentNoteId && todo.anchor == anchor) { showTodoDetails(todo.id); return; }
        }
        setStatusMessage(QStringLiteral("这条待办已不存在。"));
    });
    m_todoList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_todoList, &QListWidget::customContextMenuRequested, this, &MainWindow::showTodoContextMenu);
    connect(m_todoList, &QListWidget::itemDoubleClicked, this, &MainWindow::locateTodo);
    connect(m_noteList, &NotebookTree::moveRequested, this, [this](bool folder, qint64 id, qint64 parent) {
        if (!saveCurrentNote()) return;
        QString error;
        const bool moved = folder ? m_database->moveFolder(id, parent, &error) : m_database->moveNoteToFolder(id, parent, &error);
        if (!moved) { setStatusMessage(error, true); return; }
        m_noteCache.clear(); m_currentBodyRevision = 0;
        refreshFolders(); refreshNotes(m_currentNoteId);
    });
    connect(m_newNoteButton, &QPushButton::clicked, this, &MainWindow::createNote);
    connect(m_stickyButton, &QPushButton::clicked, this, &MainWindow::summonSticky);
    connect(m_saveTimer, &QTimer::timeout, this, [this] { saveCurrentNote(); });
    connect(m_searchTimer, &QTimer::timeout, this, [this] { refreshNotes(m_currentNoteId,NotebookTree::Refresh::Search); });

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this] { m_searchTimer->start(); });
    connect(m_folderFilter, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loadingFolders) {
            m_treeFolderId = Database::AllFolders;
            refreshNotes(m_currentNoteId);
        }
    });
    connect(m_noteFolderCombo, &QComboBox::currentIndexChanged,
            this, &MainWindow::moveCurrentNoteToSelectedFolder);
    connect(m_folderManageButton, &QPushButton::clicked, this, [this] {
        QMenu menu(this);
        QAction* createAction = menu.addAction(QStringLiteral("新建分组…"));
        QAction* childAction = menu.addAction(QStringLiteral("新建子目录…"));
        QAction* moveAction = menu.addAction(QStringLiteral("移动当前目录…"));
        menu.addSeparator();
        menu.addAction(QStringLiteral("导入文件…"), this, &MainWindow::importDocument);
        menu.addAction(QStringLiteral("导入文件夹…"), this, &MainWindow::importFolder);
        QAction* renameAction = menu.addAction(QStringLiteral("重命名当前分组…"));
        QAction* deleteAction = menu.addAction(QStringLiteral("删除当前分组…"));
        const qint64 folderId = selectedFolderFilter() > 0
            ? selectedFolderFilter()
            : m_noteFolderCombo->currentData().toLongLong();
        renameAction->setEnabled(folderId > 0);
        deleteAction->setEnabled(folderId > 0);
        NocturneUi::dressMenu(&menu);
        QAction* selected = menu.exec(
            m_folderManageButton->mapToGlobal(QPoint(0, m_folderManageButton->height())));
        if (selected == createAction)
            createFolder();
        else if (selected == childAction)
            createFolder(qMax<qint64>(0, folderId));
        else if (selected == moveAction)
            moveSelectedFolder();
        else if (selected == renameAction)
            renameSelectedFolder();
        else if (selected == deleteAction)
            deleteSelectedFolder();
    });
    connect(m_noteList, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem* raw, QTreeWidgetItem*) {
                auto* current = static_cast<NotebookItem*>(raw);
                if (!current)
                    return;
                if (current->isFolder()) { m_treeFolderId = current->data(Qt::UserRole).toLongLong(); return; }
                m_treeFolderId = current->data(Qt::UserRole + 3).toLongLong();
                const qint64 id = current->data(Qt::UserRole).toLongLong();
                if (id != m_currentNoteId) {
                    if(!saveCurrentNote()){
                        QSignalBlocker blocker(m_noteList);
                        m_noteList->setCurrentRow(m_noteList->rowForNote(m_currentNoteId), false);
                        return;
                    }
                    loadNote(id, true);
                }
            });
    connect(m_noteList, &QTreeWidget::customContextMenuRequested,
            this, &MainWindow::showNoteContextMenu);

    connect(m_titleEdit, &QLineEdit::textChanged, this, [this] { scheduleSave(Edit::Title); });
    connect(m_editor, &QTextEdit::textChanged, this, [this] {
        if (m_loadingNote || m_currentNoteId <= 0) return;
        scheduleSave();
        updateWordCount();
    });
    connect(m_editor, &QTextEdit::currentCharFormatChanged, this,
            [this](const QTextCharFormat&) { updateFormatControls(); });
    connect(m_editor, &QTextEdit::cursorPositionChanged, this, &MainWindow::updateFormatControls);
    connect(m_editor, &NoteEditor::imagePasted, this,
            [this](const QImage& image) { insertImage(image, QStringLiteral("clipboard")); });
    connect(m_editor, &NoteEditor::imageFilesDropped, this, &MainWindow::insertImagesFromFiles);

    connect(m_boldButton, &QToolButton::clicked, this, &MainWindow::toggleBold);
    connect(m_italicButton, &QToolButton::clicked, this, &MainWindow::toggleItalic);
    connect(m_underlineButton, &QToolButton::clicked, this, &MainWindow::toggleUnderline);
    connect(m_fontSizeCombo, &QComboBox::currentTextChanged, this, &MainWindow::applyFontSize);

    connect(m_todoInput, &QLineEdit::returnPressed, this, &MainWindow::addTodo);
    connect(m_todoList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item)
            return;
        QString error;
        const qint64 id = item->data(Qt::UserRole).toLongLong();
        const bool done = item->checkState() == Qt::Checked;
        if (!m_database->updateTodoDone(id, done, &error)) {
            setStatusMessage(databaseErrorText(QStringLiteral("待办保存失败"), error), true);
            return;
        }
        refreshTodos();
    });
}

void MainWindow::restoreWindowState()
{
    QSettings settings;
    const QByteArray geometry = settings.value(QStringLiteral("main/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    if (QScreen* target = screen()) {
        const QRect available = target->availableGeometry();
        setMinimumSize(qMin(920, available.width()), qMin(600, available.height()));
        resize(qMin(width(), available.width()), qMin(height(), available.height()));
        move(std::clamp(x(), available.left(), available.right() - width() + 1),
             std::clamp(y(), available.top(), available.bottom() - height() + 1));
    }
}

void MainWindow::ensureFirstNote()
{
    QString error;
    if (m_database->hasActiveNotes(&error))
        return;
    if (!error.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取笔记失败"), error), true);
        return;
    }

    const QString hotkey = globalHotkeyText().toHtmlEscaped();
    const QString html = QStringLiteral(
        "<p>白天来不及停留的念头，就在此刻慢慢展开。</p>"
        "<p>一段读到的文字，一个尚未成形的计划，<br>"
        "或是窗外的灯，和忽然安静下来的自己。</p>"
        "<h2>从这一页，开始夜航</h2>"
        "<ul><li>按 <b>Ctrl+N</b> 新建笔记，用 <b>Ctrl+K</b> 寻找文字；</li>"
        "<li>按 <b>%1</b>，随时记下一枚桌面便签；</li>"
        "<li>按 <b>F11</b> 进入专注，留一整页给此刻的想法；</li>"
        "<li>按 <b>Ctrl+P</b> 唤出航令，任何笔记和命令都能从这里抵达；</li>"
        "<li>点左上角的月亮，看看今夜真实的星空；</li>"
        "<li>点左下角的调色盘，换一种夜色。</li></ul>"
        "<p>文字会自动保存在本机。图片也可以直接粘贴或拖入。</p>"
        "<p><i>不必急着抵达。写下来，就是一次出发。</i></p>")
                             .arg(hotkey);
    QTextDocument welcome;
    welcome.setHtml(html);
    m_database->createNote(QStringLiteral("今夜，让灵感靠岸"), html, welcome.toPlainText(), &error);
    if (!error.isEmpty())
        setStatusMessage(databaseErrorText(QStringLiteral("创建欢迎笔记失败"), error), true);
}

void MainWindow::refreshNotes(qint64 preferredId, NotebookTree::Refresh mode)
{
    m_searchTimer->stop();
    if (auto* hint = m_searchEdit->findChild<QLabel*>("searchHint"))
        hint->setVisible(m_searchEdit->text().isEmpty());
    if (hasPendingEdit() && !saveCurrentNote())
        return;

    if (m_contentSuspended && (!isVisible() || isMinimized())) {
        m_listRefreshPending = true;
        return;
    }
    QString error;
    if (!rebuildCatalog(mode, &error)) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取笔记失败"), error), true);
        return;
    }
    if (m_graphActive) {
        refreshStarMap();
        updateDocumentInfo();
        return;
    }
    const auto& notes = m_noteList->summaries();
    if (notes.isEmpty()) {
        m_currentNoteId = -1;
        m_currentFolderId = Database::UnfiledFolder;
        m_currentNoteKind = QStringLiteral("note");
        m_currentBodyRevision = 0;
        m_currentContentHash.clear();
        m_currentCreatedAt = {};
        m_loadingNote = true;
        m_titleEdit->clear();
        m_editor->setReadOnly(false);
        m_editor->clear();
        m_linkedSource.reset();m_sourceSnapshot.reset();m_sourceEditor->clear();m_bodyStack->setCurrentIndex(0);
        selectCurrentFolderInEditor();
        m_loadingNote = false;
        updateDocumentInfo();
        refreshTodos();
        return;
    }

    const auto selectedId = preferredId < 0 ? m_currentNoteId : preferredId;
    const int selectedRow = qMax(0, m_noteList->rowForNote(selectedId));
    const QSignalBlocker blocker(m_noteList);
    m_noteList->setCurrentRow(selectedRow, mode == NotebookTree::Refresh::Reveal
        || (mode == NotebookTree::Refresh::Search && !m_searchEdit->text().trimmed().isEmpty()));
    const auto& selected = notes.at(selectedRow);
    if (m_contentSuspended || selected.id != m_currentNoteId
        || selected.bodyRevision != m_currentBodyRevision || selected.contentHash != m_currentContentHash) {
        loadNote(selected.id);
        return;
    }
    // A rename or folder move does not increment the body revision. Refresh
    // metadata in place without rebuilding the editor or losing undo history.
    if (selected.folderId != m_currentFolderId) {
        if (m_treeFolderId == m_currentFolderId) m_treeFolderId = selected.folderId;
        m_currentFolderId = selected.folderId;
        selectCurrentFolderInEditor();
    }
    if (m_titleEdit->text() != selected.title) {
        const QSignalBlocker titleBlocker(m_titleEdit);
        m_titleEdit->setText(selected.title);
    }
    updateDocumentInfo();
    refreshTodos();
}

void MainWindow::loadNote(qint64 noteId, bool selectingFromList)
{
    if(m_graphActive)leaveStarMap();
    if (hasPendingEdit() && (noteId == m_currentNoteId || !saveCurrentNote())) return;
    rememberReadingPosition();
    m_contentSuspended = false;
    m_sourceLoadError.clear();
    m_linkedSource = m_database->linkedSource(noteId, &m_sourceLoadError);
    m_sourceSnapshot.reset();
    if(m_linkedSource&&m_linkedSource->sourceKind=="pdf"){
        const auto pdf=PdfDocument::inspect(m_linkedSource->sourcePath,&m_sourceLoadError);
        if(pdf&&pdf->hash!=m_linkedSource->sourceHash){
            QString html,plain;PdfDocument::describe(*pdf,&html,&plain);
            const auto current=m_database->note(noteId,&m_sourceLoadError);bool skipped=false;
            if(current&&m_database->linkNote(pdf->path,pdf->hash,"pdf",current->title,html,plain,current->folderId,&skipped,&m_sourceLoadError)){
                m_noteCache.remove(noteId);m_linkedSource=m_database->linkedSource(noteId);
            }
        }
    }
    if (m_linkedSource&&m_linkedSource->sourceKind!="pdf") {
        m_sourceSnapshot = SourceFile::read(m_linkedSource->sourcePath, &m_sourceLoadError);
        if (m_sourceSnapshot) {
            if (m_sourceSnapshot->hash != m_linkedSource->sourceHash) {
                QString html,plain;
                DocumentImporter::renderDocument(m_sourceSnapshot->text,m_linkedSource->sourceKind,QFileInfo(m_linkedSource->sourcePath).absolutePath(),&html,&plain);
                const auto current=m_database->note(noteId,&m_sourceLoadError);
                if(current && m_database->updateNote(noteId,current->title,html,plain,&m_sourceLoadError,QStringLiteral("外部同步"),current->contentHash,&m_sourceSnapshot->bytes)) {
                    m_noteCache.remove(noteId);m_linkedSource->sourceHash=m_sourceSnapshot->hash;
                }
            } else if(WorkspaceStore(*m_database).cachedSource(noteId)!=m_sourceSnapshot->bytes) {
                WorkspaceStore(*m_database).cacheSource(noteId,m_sourceSnapshot->bytes,&m_sourceLoadError);
            }
        }
    }
    NoteRecord loaded;
    const int row = m_noteList->rowForNote(noteId);
    const auto* summary = row >= 0 ? &m_noteList->summaries().at(row) : nullptr;
    if (const NoteRecord* cached = m_noteCache.object(noteId);
        cached && summary && cached->bodyRevision == summary->bodyRevision
        && cached->contentHash == summary->contentHash) {
        loaded = *cached;
        static_cast<NoteSummary&>(loaded) = *summary;
    } else {
        QString error;
        const std::optional<NoteRecord> note = m_database->note(noteId, &error);
        if (!note.has_value()) {
            setStatusMessage(databaseErrorText(QStringLiteral("无法打开笔记"), error), true);
            return;
        }
        loaded = *note;
        cacheNote(loaded);
    }

    m_loadingNote = true;
    m_saveTimer->stop();
    m_currentNoteId = noteId;
    m_currentFolderId = loaded.folderId;
    m_treeFolderId = loaded.folderId;
    m_currentNoteKind = loaded.kind;
    m_currentBodyRevision = loaded.bodyRevision;
    m_currentContentHash = loaded.contentHash;
    m_currentCreatedAt = loaded.createdAt;
    m_titleEdit->setText(loaded.title);
    selectCurrentFolderInEditor();
    m_editor->setHtml(loaded.html);
    m_outline->rebuild(true);
    m_editor->setReadOnly(loaded.kind == QStringLiteral("sticky") || m_linkedSource.has_value());
    loadSourceState(noteId, loaded);
    m_editor->document()->setModified(false);
    m_pendingEdit = Edit::None;
    m_loadingNote = false;
    setStatusMessage(QStringLiteral("已保存 · %1")
                         .arg(loaded.updatedAt.toLocalTime().toString(QStringLiteral("MM-dd HH:mm"))));
    updateDocumentInfo();
    updateFormatControls();
    m_noteMeta->setToolTip(m_database->noteSourcePath(noteId));
    // A direct selection in the same catalog cannot change the tasks.
    // Linked files, on the other hand, can be synchronized during loading.
    if (selectingFromList && !m_linkedSource) applyTodoMarkers();
    else refreshTodos();
    if(!m_historyJump && (m_navigationHistory.isEmpty() || m_navigationHistory.value(m_navigationIndex)!=noteId)) {
        while(m_navigationHistory.size()>m_navigationIndex+1)m_navigationHistory.removeLast();
        m_navigationHistory.append(noteId);if(m_navigationHistory.size()>100)m_navigationHistory.removeFirst();
        m_navigationIndex=int(m_navigationHistory.size())-1;
    }
    m_backButton->setEnabled(m_navigationIndex>0);
    m_forwardButton->setEnabled(m_navigationIndex+1<m_navigationHistory.size());
}

bool MainWindow::saveCurrentNote(bool force)
{
    Q_UNUSED(force)
    if (m_currentNoteId < 0 || m_loadingNote)
        return true;
    if (!hasPendingEdit())
        return true;

    QString title = m_titleEdit->text().trimmed();
    if (title.isEmpty())
        title = QStringLiteral("无标题笔记");

    // Serializing Qt's document normalizes imported HTML. A pure rename must
    // leave the original bytes and revision alone, including on a cache miss.
    const bool editingBody = m_pendingEdit == Edit::Body
        && !(m_currentNoteKind == QStringLiteral("sticky") && m_editor->isReadOnly())
        && !(m_linkedSource && m_linkedSource->sourceKind == "pdf");
    QString html, plainText, sourceText;
    auto serializeBody = [&] {
        if (m_linkedSource && m_sourceSnapshot) {
            sourceText = m_sourceEditor->toPlainText();
            DocumentImporter::renderDocument(sourceText, m_linkedSource->sourceKind,
                QFileInfo(m_linkedSource->sourcePath).absolutePath(), &html, &plainText);
        } else {
            html = m_editor->toHtml();
            plainText = m_editor->toPlainText();
        }
    };
    if (editingBody) serializeBody();
    const auto hash = editingBody ? Database::contentHash(html) : m_currentContentHash;
    const bool sourceChanged = editingBody && m_linkedSource && m_sourceSnapshot
        && sourceText != m_sourceSnapshot->text;
    const bool metadataOnly = hash == m_currentContentHash && !sourceChanged;

    QString error;
    std::optional<LinkedSourceRecord> linkedSource;
    QByteArray linkedBytes;
    SourceWriteResult sourceWrite;
    if (!metadataOnly && m_currentNoteKind == QStringLiteral("note")) {
        linkedSource = m_database->linkedSource(m_currentNoteId, &error);
        if (!error.isEmpty()) {
            setStatusMessage(databaseErrorText(QStringLiteral("读取对接文件失败"), error), true);
            m_saveTimer->start(1600);
            return false;
        }
        if (linkedSource.has_value()) {
            const auto current=m_database->note(m_currentNoteId,&error);
            if(!m_sourceSnapshot || !current || current->contentHash!=m_currentContentHash) {
                keepRecoveryDraft(html,plainText);
                setStatusMessage(QStringLiteral("文档已变化，编辑草稿保留在恢复中心；请比较版本。"),true);return false;
            }
            if(!WorkspaceStore(*m_database).capture(m_currentNoteId,QStringLiteral("写回源文件前"),&error)){
                setStatusMessage(error,true);return false;
            }
            sourceWrite=SourceFile::write(*m_sourceSnapshot,sourceText,QDir(m_database->dataDirectory()).filePath("write-recovery"));
            if(!sourceWrite.success()){
                const bool preserved=keepRecoveryDraft(html,plainText);
                m_sourceState->setText(sourceWrite.error);
                setStatusMessage(sourceWrite.error+(preserved?QStringLiteral(" · 新稿已保存到恢复中心"):QString()),true);return false;
            }
            linkedBytes=sourceWrite.bytes;
        }
    }
    const bool saved = metadataOnly
        ? m_database->renameNote(m_currentNoteId, title, &error)
        : m_database->updateNote(m_currentNoteId, title, html, plainText, &error,QStringLiteral("编辑保存"),m_currentContentHash,linkedSource?&linkedBytes:nullptr);
    if (!saved) {
        if (!editingBody) serializeBody();
        keepRecoveryDraft(html,plainText);
        setStatusMessage(databaseErrorText(QStringLiteral("自动保存失败"), error), true);
        m_saveTimer->start(1600);
        return false;
    }
    if (linkedSource.has_value()) {
        QString linkedError;
        m_sourceSnapshot=SourceFile::decode(linkedBytes,&linkedError);
        if(m_sourceSnapshot)m_sourceSnapshot->path=linkedSource->sourcePath;
        if(!SourceFile::finishWrite(sourceWrite,&linkedError))setStatusMessage(linkedError,true);
        m_sourceState->setText(QStringLiteral("已写回 · %1").arg(QFileInfo(linkedSource->sourcePath).fileName()));
    }
    m_pendingEdit = Edit::None;
    m_editor->document()->setModified(false);
    m_sourceEditor->document()->setModified(false);
    const QDateTime updatedAt = QDateTime::currentDateTimeUtc();

    if (metadataOnly) {
        // A title change does not resolve an outstanding recovery draft.
        if (auto* cached = m_noteCache.object(m_currentNoteId)) {
            cached->title = title;
            cached->updatedAt = updatedAt;
        }
        const int row = m_noteList->rowForNote(m_currentNoteId);
        if (row >= 0) {
            auto summary = m_noteList->summaries().at(row);
            summary.title = title;
            summary.updatedAt = updatedAt;
            m_noteList->updateNote(summary);
        }
    } else {
        WorkspaceStore(*m_database).clearDraft(m_currentNoteId);
        if (hash != m_currentContentHash) ++m_currentBodyRevision;
        m_currentContentHash = hash;
        NoteRecord cached;
        cached.id = m_currentNoteId;
        cached.folderId = m_currentFolderId;
        cached.title = title;
        cached.html = html;
        cached.plainText = plainText;
        cached.excerpt = Database::noteExcerpt(plainText);
        cached.kind = m_currentNoteKind;
        cached.bodyRevision = m_currentBodyRevision;
        cached.contentHash = m_currentContentHash;
        cached.createdAt = m_currentCreatedAt;
        cached.updatedAt = updatedAt;
        cacheNote(cached);
        m_noteList->updateNote(cached);
    }

    setStatusMessage(QStringLiteral("已自动保存 · %1")
                         .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))));

    refreshTodos();
    return true;
}

void MainWindow::scheduleSave(Edit edit)
{
    if (m_loadingNote || m_currentNoteId < 0)
        return;
    if (m_pendingEdit != Edit::Body)
        m_pendingEdit = edit;
    m_saveStateLabel->setStyleSheet(QString());
    m_saveStateLabel->setText(QStringLiteral("正在编辑…"));
    m_saveTimer->start();
}

void MainWindow::createNote()
{
    if (!showNotes()) return;
    if(!saveCurrentNote(true))return;
    QString error;
    const qint64 filterFolder = selectedFolderFilter();
    const qint64 destinationFolder = filterFolder > 0
        ? filterFolder
        : Database::UnfiledFolder;
    const qint64 id = m_database->createNote(QStringLiteral("新笔记"),
                                             QStringLiteral("<p><br></p>"),
                                             QString(),
                                             &error,
                                             destinationFolder);
    if (id <= 0) {
        setStatusMessage(databaseErrorText(QStringLiteral("新建笔记失败"), error), true);
        return;
    }
    if(m_graphActive)leaveStarMap();
    clearCatalogFilters();
    m_searchEdit->clear();
    refreshNotes(id,NotebookTree::Refresh::Reveal);
    m_titleEdit->selectAll();
    m_titleEdit->setFocus();
}

void MainWindow::collectStickies()
{
    if (!saveCurrentNote(true))
        return;
    for (StickyNoteWindow* window : m_stickyWindows) {
        if (window)
            window->flushSave();
    }

    QString error;
    const QList<NoteSummary> summaries = m_database->listNoteSummaries(QString(), &error);
    if (!error.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取便签失败"), error), true);
        return;
    }
    QList<NoteSummary> stickies;
    for (const NoteSummary& summary : summaries) {
        if (summary.kind == QStringLiteral("sticky"))
            stickies.append(summary);
    }
    if (stickies.isEmpty()) {
        NocturneDialogs::information(this,
                                 QStringLiteral("收舟入册"),
                                 QStringLiteral("尚无可入册的桌面便签。先记下一枚灵感，再回来整理。"));
        return;
    }

    NocturneDialog dialog(this);
    dialog.setObjectName(QStringLiteral("collectStickiesDialog"));
    dialog.setWindowTitle(QStringLiteral("收舟入册 · 夜航"));
    dialog.setWindowIcon(NocturneBrand::appIcon());
    dialog.resize(610, 570);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(28, 24, 28, 22);
    layout->setSpacing(11);

    auto* heading = new QLabel(QStringLiteral("收舟入册"), &dialog);
    heading->setObjectName(QStringLiteral("collectHeading"));
    QFont headingFont(NocturneUi::serifFamily(), 22);
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    auto* description = new QLabel(
        QStringLiteral("勾选要汇集的便签；拖动条目可调整它们在正式笔记中的先后。"),
        &dialog);
    description->setObjectName(QStringLiteral("collectHint"));
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* stickyList = new QListWidget(&dialog);
    stickyList->setObjectName(QStringLiteral("collectStickyList"));
    stickyList->setDragDropMode(QAbstractItemView::InternalMove);
    stickyList->setDefaultDropAction(Qt::MoveAction);
    stickyList->setSelectionMode(QAbstractItemView::SingleSelection);
    stickyList->setMinimumHeight(235);
    for (const NoteSummary& sticky : stickies) {
        QString excerpt = sticky.excerpt.simplified();
        if (excerpt.isEmpty())
            excerpt = QStringLiteral("空白便签");
        const QString updated = sticky.updatedAt.isValid()
            ? sticky.updatedAt.toLocalTime().toString(QStringLiteral("MM-dd  HH:mm"))
            : QStringLiteral("刚刚");
        auto* item = new QListWidgetItem(
            QStringLiteral("%1\n%2  ·  %3")
                .arg(sticky.title.trimmed().isEmpty() ? QStringLiteral("快速便签")
                                                      : sticky.title.trimmed(),
                     excerpt.left(60),
                     updated),
            stickyList);
        item->setData(Qt::UserRole, sticky.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable
                       | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
        item->setCheckState(Qt::Checked);
        item->setSizeHint(QSize(0, 62));
    }
    layout->addWidget(stickyList, 1);

    auto* selectionRow = new QHBoxLayout;
    selectionRow->setSpacing(12);
    auto* selectionSummary = new QLabel(&dialog);
    selectionSummary->setObjectName(QStringLiteral("collectHint"));
    selectionRow->addWidget(selectionSummary, 1);
    auto* selectAllButton = new QPushButton(QStringLiteral("全选"), &dialog);
    selectAllButton->setObjectName(QStringLiteral("quietButton"));
    auto* clearButton = new QPushButton(QStringLiteral("清空"), &dialog);
    clearButton->setObjectName(QStringLiteral("quietButton"));
    selectionRow->addWidget(selectAllButton);
    selectionRow->addWidget(clearButton);
    layout->addLayout(selectionRow);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(10);
    auto* titleEdit = new QLineEdit(
        QStringLiteral("夜航拾遗 · %1")
            .arg(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"))),
        &dialog);
    titleEdit->setObjectName(QStringLiteral("collectNoteTitle"));
    titleEdit->setMaxLength(160);
    auto* titleLabel = new QLabel(QStringLiteral("笔记名称"), &dialog);
    titleLabel->setObjectName(QStringLiteral("collectFormLabel"));
    form->addRow(titleLabel, titleEdit);
    auto* folderCombo = new FolderComboBox(&dialog);
    folderCombo->setObjectName(QStringLiteral("collectFolderCombo"));
    const QList<FolderRecord> folders = m_database->listFolders(&error);
    if (!error.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取分组失败"), error), true);
        return;
    }
    folderCombo->setFolders(folders);
    const int currentFolderIndex = folderCombo->findData(
        m_currentFolderId > 0 ? m_currentFolderId : Database::UnfiledFolder);
    folderCombo->setCurrentIndex(std::max(0, currentFolderIndex));
    auto* folderLabel = new QLabel(QStringLiteral("归入分组"), &dialog);
    folderLabel->setObjectName(QStringLiteral("collectFormLabel"));
    form->addRow(folderLabel, folderCombo);
    layout->addLayout(form);

    auto* preservationHint = new QLabel(
        QStringLiteral("入册以后，原来的便签还在。"), &dialog);
    preservationHint->setObjectName(QStringLiteral("collectHint"));
    layout->addWidget(preservationHint);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok
                                             | QDialogButtonBox::Cancel,
                                         &dialog);
    QPushButton* acceptButton = buttons->button(QDialogButtonBox::Ok);
    acceptButton->setText(QStringLiteral("收舟入册"));
    acceptButton->setObjectName(QStringLiteral("collectStickiesAccept"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons);

    const auto updateSelection = [stickyList, selectionSummary, titleEdit, acceptButton] {
        int checked = 0;
        for (int row = 0; row < stickyList->count(); ++row) {
            if (stickyList->item(row)->checkState() == Qt::Checked)
                ++checked;
        }
        selectionSummary->setText(QStringLiteral("已选 %1 / %2 枚")
                                      .arg(checked)
                                      .arg(stickyList->count()));
        acceptButton->setEnabled(checked > 0 && !titleEdit->text().trimmed().isEmpty());
    };
    connect(stickyList, &QListWidget::itemChanged, &dialog,
            [updateSelection](QListWidgetItem*) { updateSelection(); });
    connect(titleEdit, &QLineEdit::textChanged, &dialog,
            [updateSelection](const QString&) { updateSelection(); });
    connect(selectAllButton, &QPushButton::clicked, &dialog, [stickyList] {
        for (int row = 0; row < stickyList->count(); ++row)
            stickyList->item(row)->setCheckState(Qt::Checked);
    });
    connect(clearButton, &QPushButton::clicked, &dialog, [stickyList] {
        for (int row = 0; row < stickyList->count(); ++row)
            stickyList->item(row)->setCheckState(Qt::Unchecked);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateSelection();

    if (dialog.exec() != QDialog::Accepted)
        return;

    QList<qint64> selectedIds;
    for (int row = 0; row < stickyList->count(); ++row) {
        QListWidgetItem* item = stickyList->item(row);
        if (item->checkState() == Qt::Checked)
            selectedIds.append(item->data(Qt::UserRole).toLongLong());
    }
    const qint64 folderId = folderCombo->currentData().toLongLong();
    const qint64 noteId = m_database->collectStickyNotes(selectedIds,
                                                         titleEdit->text(),
                                                         folderId,
                                                         &error);
    if (noteId <= 0) {
        setStatusMessage(databaseErrorText(QStringLiteral("收舟入册失败"), error), true);
        return;
    }

    m_noteCache.clear();
    m_searchTimer->stop();
    m_searchEdit->clear();
    if(m_graphActive)leaveStarMap();
    clearCatalogFilters();
    refreshFolders(folderId);
    refreshNotes(noteId);
    setStatusMessage(QStringLiteral("已将 %1 枚便签收入“%2”")
                         .arg(selectedIds.size())
                         .arg(titleEdit->text().simplified()));
}

void MainWindow::configureGlobalHotkey()
{
    if (!m_globalHotkey)
        return;

    NocturneDialog dialog(this);
    dialog.setObjectName(QStringLiteral("hotkeyDialog"));
    dialog.setWindowTitle(QStringLiteral("唤笺快捷键 · 夜航"));
    dialog.setWindowIcon(NocturneBrand::appIcon());
    dialog.resize(540, 360);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(28, 24, 28, 22);
    layout->setSpacing(12);

    auto* heading = new QLabel(QStringLiteral("唤笺快捷键"), &dialog);
    heading->setObjectName(QStringLiteral("hotkeyHeading"));
    QFont headingFont(NocturneUi::serifFamily(), 22);
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    auto* hint = new QLabel(
        QStringLiteral("按下一个组合键，用于在其他应用或游戏前台时新建桌面便签。"),
        &dialog);
    hint->setObjectName(QStringLiteral("hotkeyHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    auto* sequenceLabel = new QLabel(QStringLiteral("全局组合"), &dialog);
    sequenceLabel->setObjectName(QStringLiteral("hotkeyFormLabel"));
    auto* sequenceEdit = new QKeySequenceEdit(m_globalHotkey->sequence(), &dialog);
    sequenceEdit->setObjectName(QStringLiteral("hotkeySequenceEdit"));
    sequenceEdit->setMaximumSequenceLength(1);
    sequenceEdit->setClearButtonEnabled(true);
    form->addRow(sequenceLabel, sequenceEdit);
    layout->addLayout(form);

    auto* validationLabel = new QLabel(&dialog);
    validationLabel->setObjectName(QStringLiteral("hotkeyValidationLabel"));
    validationLabel->setWordWrap(true);
    validationLabel->setMinimumHeight(42);
    layout->addWidget(validationLabel);

    auto* utilityRow = new QHBoxLayout;
    auto* currentLabel = new QLabel(
        QStringLiteral("当前绑定：%1").arg(globalHotkeyText()), &dialog);
    currentLabel->setObjectName(QStringLiteral("hotkeyHint"));
    utilityRow->addWidget(currentLabel, 1);
    auto* resetButton = new QPushButton(QStringLiteral("恢复默认"), &dialog);
    resetButton->setObjectName(QStringLiteral("quietButton"));
    utilityRow->addWidget(resetButton);
    layout->addLayout(utilityRow);
    layout->addStretch(1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save
                                             | QDialogButtonBox::Cancel,
                                         &dialog);
    QPushButton* saveButton = buttons->button(QDialogButtonBox::Save);
    saveButton->setText(QStringLiteral("应用快捷键"));
    saveButton->setObjectName(QStringLiteral("hotkeyApplyButton"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons);

    const auto showValidation = [validationLabel, saveButton](
                                    const QKeySequence& sequence) {
        QString validationError;
        const bool valid = GlobalHotkey::validate(sequence, &validationError);
        validationLabel->setText(
            valid ? QStringLiteral("组合有效；应用时会检查是否已被其他程序占用。")
                  : validationError);
        validationLabel->setStyleSheet(
            valid ? QString() : QStringLiteral("color: #D5847D;"));
        saveButton->setEnabled(valid);
    };
    connect(sequenceEdit, &QKeySequenceEdit::keySequenceChanged, &dialog,
            [showValidation](const QKeySequence& sequence) {
                showValidation(sequence);
            });
    connect(resetButton, &QPushButton::clicked, &dialog,
            [sequenceEdit] { sequenceEdit->setKeySequence(GlobalHotkey::defaultSequence()); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(saveButton, &QPushButton::clicked, &dialog,
            [this, &dialog, sequenceEdit, validationLabel] {
                const QKeySequence previous = m_globalHotkey->sequence();
                const QKeySequence candidate = sequenceEdit->keySequence();
                QString error;
                if (!m_globalHotkey->setSequence(candidate, &error)) {
                    validationLabel->setText(error);
                    validationLabel->setStyleSheet(QStringLiteral("color: #D5847D;"));
                    return;
                }

                QSettings settings;
                settings.setValue(GlobalHotkey::settingsKey(),
                                  GlobalHotkey::portableText(candidate));
                settings.sync();
                if (settings.status() != QSettings::NoError) {
                    QString restoreError;
                    m_globalHotkey->setSequence(previous, &restoreError);
                    validationLabel->setText(
                        restoreError.isEmpty()
                            ? QStringLiteral("无法写入快捷键设置；已恢复原绑定。")
                            : QStringLiteral("无法写入设置；%1").arg(restoreError));
                    validationLabel->setStyleSheet(QStringLiteral("color: #D5847D;"));
                    return;
                }

                updateGlobalHotkeyPresentation();
                setStatusMessage(QStringLiteral("全局快捷键已改为 %1")
                                     .arg(globalHotkeyText()));
                dialog.accept();
            });
    showValidation(sequenceEdit->keySequence());
    dialog.exec();
}

void MainWindow::renameCurrentNote()
{
    if (m_currentNoteId < 0)
        return;
    m_titleEdit->setFocus(Qt::ShortcutFocusReason);
    m_titleEdit->selectAll();
    setStatusMessage(QStringLiteral("输入新名称后会自动保存"));
}

void MainWindow::showNoteContextMenu(const QPoint& position)
{
    NotebookItem* item = m_noteList->itemAt(position);
    if (!item)
        return;
    m_noteList->setCurrentItem(item);
    if(!item->isFolder() && item->data(Qt::UserRole).toLongLong()!=m_currentNoteId)return;

    QMenu menu(this);
    if (item->isFolder()) {
        const qint64 id = item->data(Qt::UserRole).toLongLong();
        m_treeFolderId = id;
        menu.addAction(QStringLiteral("新建笔记"), this, &MainWindow::createNote);
        menu.addAction(QStringLiteral("新建子目录…"), this, [this, id] { createFolder(id); });
        menu.addAction(QStringLiteral("导入文件…"), this, &MainWindow::importDocument);
        menu.addAction(QStringLiteral("导入文件夹…"), this, &MainWindow::importFolder);
        if (id > 0) {
            NocturneUi::menuCaption(&menu, QStringLiteral("归类与关联"));
            menu.addAction(QStringLiteral("属性与分类…"),this,[this,id]{editItemMetadata({ItemKind::Folder,id});});
            menu.addAction(QStringLiteral("关联资料…"),this,[this,id]{editItemRelations({ItemKind::Folder,id});});
            menu.addAction(MemoryLibraryStore(*m_database).forFolder(id)?QStringLiteral("管理 AI 记忆组…"):QStringLiteral("设为 AI 记忆组…"),this,[this,id]{QString error;auto value=MemoryLibraryStore(*m_database).registerFolder(id,&error);if(!value){setStatusMessage(error,true);return;}QSettings().setValue("ai/lastMemoryLibrary",value->id);showMemoryLibrary();});
            if(!WorkspaceStore(*m_database).linkedFolderPath(id).isEmpty())menu.addAction(QStringLiteral("重新关联目录位置…"),this,&MainWindow::relinkSelectedDirectory);
            const QString sourcePath = WorkspaceStore(*m_database).linkedFolderPath(id);
            if (!sourcePath.isEmpty()) {
                if (!ManagedStorage(*m_database).containing(sourcePath))
                    menu.addAction(QStringLiteral("保存目录副本到夜航…"), this, &MainWindow::preserveSelectedDirectory);
                const bool configured = WorkspaceStore(*m_database).refreshRootPaths().contains(sourcePath, Qt::CaseInsensitive);
                menu.addAction(configured ? QStringLiteral("取消此刷新目录设置") : QStringLiteral("设置为刷新目录…"),
                    this, &MainWindow::configureSelectedRefreshRoot);
            }
            NocturneUi::menuCaption(&menu, QStringLiteral("整理"));
            menu.addAction(QStringLiteral("重命名目录…"), this, &MainWindow::renameSelectedFolder);
            menu.addAction(QStringLiteral("移动目录…"), this, &MainWindow::moveSelectedFolder);
            menu.addAction(QStringLiteral("删除目录（笔记保留）…"), this, &MainWindow::deleteSelectedFolder);
        }
        NocturneUi::dressMenu(&menu);
        menu.exec(m_noteList->viewport()->mapToGlobal(position));
        return;
    }
    QAction* openStickyAction = nullptr;
    QAction* collectStickyAction = nullptr;
    if (item->data(Qt::UserRole + 4).toString() == QStringLiteral("sticky")) {
        openStickyAction = menu.addAction(QStringLiteral("在桌面打开"));
        collectStickyAction = menu.addAction(QStringLiteral("收舟入册…"));
        menu.addSeparator();
    }
    QAction* renameAction = menu.addAction(QStringLiteral("重命名"));
    const qint64 noteId=item->data(Qt::UserRole).toLongLong();
    menu.addAction(QStringLiteral("属性与分类…"),this,[this,noteId]{editItemMetadata({ItemKind::Note,noteId});});
    menu.addAction(QStringLiteral("关联资料…"),this,[this,noteId]{editItemRelations({ItemKind::Note,noteId});});
    const bool pinned=WorkspaceStore(*m_database).activity(noteId).pinned;
    menu.addAction(pinned?QStringLiteral("取消置顶"):QStringLiteral("置顶笔记"),this,[this,noteId,pinned]{QString error;if(!WorkspaceStore(*m_database).setPinned(noteId,!pinned,&error))setStatusMessage(error,true);else refreshNotes(m_currentNoteId);});
    menu.addAction(QStringLiteral("航迹 · 修改记录…"),this,&MainWindow::showHistory);
    QAction* deleteAction = menu.addAction(QStringLiteral("移到回收站"));
    NocturneUi::dressMenu(&menu);
    QAction* selected = menu.exec(m_noteList->viewport()->mapToGlobal(position));
    if (openStickyAction && selected == openStickyAction)
        openSticky(item->data(Qt::UserRole).toLongLong());
    else if (collectStickyAction && selected == collectStickyAction)
        collectStickies();
    else if (selected == renameAction)
        renameCurrentNote();
    else if (selected == deleteAction)
        deleteCurrentNote();
}

void MainWindow::deleteCurrentNote()
{
    if (m_currentNoteId < 0)
        return;
    if(!saveCurrentNote())return;
    if (NocturneDialogs::question(this,
                              QStringLiteral("移到回收站"),
                              QStringLiteral("将当前笔记移到回收站？可从“恢复中心”找回。\n对接文档的磁盘源文件会保留。"),
                              QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    QString error;
    if (!m_database->softDeleteNote(m_currentNoteId, &error)) {
        setStatusMessage(databaseErrorText(QStringLiteral("删除失败"), error), true);
        return;
    }
    m_noteCache.remove(m_currentNoteId);
    m_currentNoteId = -1;
    refreshNotes();
    if (m_noteList->count() == 0)
        createNote();
}


void MainWindow::importDocument()
{
    if (!showNotes()) return;
    const QStringList files = NocturneDialogs::getOpenFileNames(this, QStringLiteral("导入文档（可多选）"), QString(),
        QStringLiteral("支持的文档 (*.md *.markdown *.txt *.html *.htm *.pdf);;Markdown (*.md *.markdown);;纯文本 (*.txt);;HTML (*.html *.htm);;PDF (*.pdf)"));
    if (!files.isEmpty()) runImport(files);
}

void MainWindow::importFolder()
{
    if (!showNotes()) return;
    const QString directory = NocturneDialogs::getExistingDirectory(this, QStringLiteral("导入文件夹为目录"));
    if (!directory.isEmpty()) runImport({directory});
}

void MainWindow::runImport(const QStringList& paths, qint64 parentFolder)
{
    if (paths.isEmpty() || !saveCurrentNote()) return;
    const auto storage = NocturneDialogs::chooseStorage(this, QStringLiteral("文档"));
    if (!storage) return;
    if (parentFolder < 0) parentFolder = qMax<qint64>(0, selectedFolderFilter());
    NocturneDialog dialog(this);
    dialog.setObjectName(QStringLiteral("importProgressDialog"));
    dialog.setWindowTitle(QStringLiteral("收纳文档 · 夜航"));
    dialog.resize(490, 260);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(28, 24, 28, 24); layout->setSpacing(16);
    auto* title = new QLabel(QStringLiteral("正在收纳文档"), dialog.body());
    title->setObjectName(QStringLiteral("dialogHeading")); layout->addWidget(title);
    auto* hint = new QLabel(*storage == StorageMode::Managed
        ? QStringLiteral("保存到夜航文档目录，保留原件及相对图片；重复导入保留已编辑副本。")
        : QStringLiteral("保留目录层级；编辑写回原文件。源目录需自行保留与备份。"), dialog.body());
    hint->setObjectName(QStringLiteral("dialogMessage")); hint->setWordWrap(true); layout->addWidget(hint);
    auto* progress = new QProgressBar(dialog.body()); progress->setRange(0, 0); progress->setFixedHeight(4);
    layout->addWidget(progress);
    auto* current = new QLabel(QStringLiteral("准备读取…"), dialog.body());
    current->setObjectName(QStringLiteral("dialogMessage")); current->setWordWrap(true); layout->addWidget(current);
    auto* cancel = new QPushButton(QStringLiteral("取消"), dialog.body()); layout->addWidget(cancel, 0, Qt::AlignRight);
    DocumentImporter worker(paths, parentFolder);
    worker.setStorageMode(*storage);
    connect(&worker, &DocumentImporter::progress, &dialog, [current](int imported, int skipped, const QString& file) {
        current->setText(QStringLiteral("已导入 %1 · 跳过 %2\n%3").arg(imported).arg(skipped).arg(file));
    });
    connect(&worker, &QThread::finished, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(&dialog, &QDialog::rejected, &worker, &QThread::requestInterruption);
    worker.start();
    dialog.exec();
    const bool cancelled = worker.isRunning();
    if (cancelled) worker.requestInterruption();
    worker.wait();
    if(worker.lastNoteId>0){if(m_graphActive)leaveStarMap();clearCatalogFilters();}
    m_searchEdit->clear(); m_treeFolderId = Database::AllFolders;
    refreshFolders(); refreshNotes(worker.lastNoteId > 0 ? worker.lastNoteId : m_currentNoteId);
    QString report = QStringLiteral("已导入 %1 篇 · 跳过 %2 项 · 失败 %3 项")
        .arg(worker.imported).arg(worker.skipped).arg(worker.errors.size());
    if (cancelled) report += QStringLiteral("\n导入已取消，已完成的文档保留在笔记库中。");
    if (!worker.errors.isEmpty()) report += "\n\n" + worker.errors.mid(0, 8).join("\n");
    setStatusMessage(report.section('\n', 0, 0), !worker.errors.isEmpty());
    NocturneDialogs::information(this, QStringLiteral("导入结果"), report);
}

void MainWindow::setSelectionTodo()
{
    if (m_currentNoteId <= 0 || m_editor->isReadOnly() || !m_editor->textCursor().hasSelection()) {
        setStatusMessage(QStringLiteral("请先在正文中选中一段文字。")); return;
    }
    const QTextCursor selection = m_editor->textCursor();
    if (selection.selectedText().trimmed().isEmpty()) return;
    QSet<QString> liveAnchors;
    for (const auto& todo : m_database->listTodos())
        if (todo.noteId == m_currentNoteId && !todo.anchor.isEmpty()) liveAnchors.insert(todo.anchor);
    for (auto block = m_editor->document()->findBlock(selection.selectionStart()); block.isValid() && block.position() <= selection.selectionEnd(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (fragment.isValid() && fragment.position() < selection.selectionEnd()
                && fragment.position() + fragment.length() > selection.selectionStart()
                && !fragment.charFormat().anchorHref().isEmpty()
                && (!fragment.charFormat().anchorHref().startsWith(QStringLiteral("nocturne-todo:"))
                    || liveAnchors.contains(fragment.charFormat().anchorHref().mid(14)))) {
                setStatusMessage(QStringLiteral("选区含链接或已有待办，请选择普通文字。")); return;
            }
        }
    }
    if (!saveCurrentNote()) return;
    const QString anchor = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString selected = m_editor->markSelectionTodo(anchor);
    if (selected.trimmed().isEmpty()) return;
    QString error;
    const qint64 id = m_database->createLinkedTodo(m_currentNoteId, m_currentBodyRevision, selected,
        anchor, m_editor->toHtml(), m_editor->toPlainText(), &error);
    if (!id) { m_editor->undo(); setStatusMessage(error, true); return; }
    m_saveTimer->stop();
    m_pendingEdit = Edit::None;
    m_noteCache.remove(m_currentNoteId);
    if (const auto note = m_database->note(m_currentNoteId); note.has_value()) {
        m_currentBodyRevision = note->bodyRevision; m_currentContentHash = note->contentHash; cacheNote(*note);
    }
    m_editor->document()->setModified(false);
    refreshNotes(m_currentNoteId);
    setStatusMessage(QStringLiteral("已设置文段待办 · 双击右侧待办可回到这里"));
}

void MainWindow::locateTodo(QListWidgetItem* item)
{
    if (!item || item->data(Qt::UserRole + 1).toLongLong() <= 0) return;
    const qint64 id = item->data(Qt::UserRole + 1).toLongLong();
    const QString anchor = item->data(Qt::UserRole + 2).toString();
    navigateToTodo(id, anchor);
}

void MainWindow::navigateToTodo(qint64 id, const QString& anchor)
{
    if (!saveCurrentNote()) return;
    if(m_graphActive)leaveStarMap();
    clearCatalogFilters();
    m_searchEdit->clear(); m_treeFolderId = Database::AllFolders;
    refreshFolders(); refreshNotes(id,NotebookTree::Refresh::Reveal);
    if (m_currentNoteId != id || !m_editor->locateTodo(anchor))
        setStatusMessage(QStringLiteral("源文段已移除，待办文字仍保留。"));
}

void MainWindow::insertMarkdown()
{
    if (m_editor->isReadOnly()) return;
    NocturneDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("按 Markdown 插入 · 夜航")); dialog.resize(620, 450);
    auto* layout = new QVBoxLayout(dialog.body()); layout->setContentsMargins(24, 20, 24, 20);
    auto* hint = new QLabel(QStringLiteral("支持分级标题、列表、引用、代码、链接、表格等常用 Markdown 格式。"), dialog.body());
    hint->setWordWrap(true); layout->addWidget(hint);
    auto* source = new QTextEdit(dialog.body()); source->setAcceptRichText(false);
    source->setObjectName(QStringLiteral("markdownSourceInput"));
    source->setPlaceholderText(QStringLiteral("## 二级标题\n\n- 列表项目\n\n**重点文字**"));
    layout->addWidget(source, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog.body());
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("插入到光标处"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted) m_editor->insertMarkdownText(source->toPlainText());
}

void MainWindow::moveSelectedFolder()
{
    const qint64 id = selectedFolderFilter();
    if (id <= 0) return;
    NocturneDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("移动目录 · 夜航")); dialog.resize(420, 210);
    auto* layout = new QVBoxLayout(dialog.body()); layout->setContentsMargins(24, 24, 24, 24);
    layout->addWidget(new QLabel(QStringLiteral("选择目标父目录"), dialog.body()));
    auto* target = new FolderComboBox(dialog.body());
    target->setFolders(m_database->listFolders(), false, QStringLiteral("顶级目录"), id);
    layout->addWidget(target);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog.body());
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("移动"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons); connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    QString error;
    if (!m_database->moveFolder(id, target->currentData().toLongLong(), &error)) { setStatusMessage(error, true); return; }
    refreshFolders(); refreshNotes(m_currentNoteId);
}


void MainWindow::exportDocument()
{
    if (m_currentNoteId < 0)
        return;
    saveCurrentNote(true);
    QString suggested = m_titleEdit->text().trimmed();
    if (suggested.isEmpty())
        suggested = QStringLiteral("夜航-笔记");

    QString selectedFilter;
    QString path = NocturneDialogs::getSaveFileName(
        this,
        QStringLiteral("导出当前笔记"),
        suggested + QStringLiteral(".html"),
        QStringLiteral("HTML 网页 (*.html);;Markdown (*.md);;纯文本 (*.txt)"),
        &selectedFilter);
    if (path.isEmpty())
        return;

    QByteArray output;
    if (selectedFilter.startsWith(QStringLiteral("Markdown"))) {
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".md");
        output = m_editor->markdownForExport().toUtf8();
    } else if (selectedFilter.startsWith(QStringLiteral("纯文本"))) {
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".txt");
        output = m_editor->toPlainText().toUtf8();
    } else {
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".html");
        output = m_editor->toHtml().toUtf8();
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(output) != output.size()) {
        setStatusMessage(QStringLiteral("导出失败：%1").arg(file.errorString()), true);
        return;
    }
    file.close();
    setStatusMessage(QStringLiteral("已导出到 %1").arg(QDir::toNativeSeparators(path)));
}

qint64 MainWindow::selectedFolderFilter() const
{
    if (m_treeFolderId >= 0) return m_treeFolderId;
    if (!m_folderFilter || m_folderFilter->currentIndex() < 0)
        return Database::AllFolders;
    return m_folderFilter->currentData().toLongLong();
}

void MainWindow::refreshFolders(qint64 preferredFilter)
{
    QString error;
    const QList<FolderRecord> folders = m_database->listFolders(&error);
    if (!error.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取分组失败"), error), true);
        return;
    }

    m_loadingFolders = true;
    const QSignalBlocker filterBlocker(m_folderFilter);
    const QSignalBlocker noteFolderBlocker(m_noteFolderCombo);

    m_folderFilter->setFolders(folders, true);
    m_noteFolderCombo->setFolders(folders);
    if(m_todoFolderFilter){QSignalBlocker blocker(m_todoFolderFilter);const auto selected=m_todoFolderFilter->currentIndex()<0?Database::AllFolders:m_todoFolderFilter->currentData().toLongLong();static_cast<FolderComboBox*>(m_todoFolderFilter)->setFolders(folders,true);m_todoFolderFilter->setCurrentIndex(std::max(0,m_todoFolderFilter->findData(selected)));}

    int filterIndex = m_folderFilter->findData(preferredFilter);
    if (filterIndex < 0)
        filterIndex = 0;
    m_folderFilter->setCurrentIndex(filterIndex);
    selectCurrentFolderInEditor();
    m_loadingFolders = false;
}

void MainWindow::createFolder(qint64 parentId)
{
    bool accepted = false;
    const QString name = NocturneDialogs::getText(this,
                                               QStringLiteral("新建分组"),
                                               QStringLiteral("分组名称"),
                                               QLineEdit::Normal,
                                               QString(),
                                               &accepted).simplified();
    if (!accepted || name.isEmpty())
        return;

    QString error;
    const qint64 id = m_database->createFolder(name, &error, parentId);
    if (id <= 0) {
        setStatusMessage(databaseErrorText(QStringLiteral("新建分组失败"), error), true);
        return;
    }
    const qint64 filter = selectedFolderFilter();
    clearCatalogFilters();
    refreshFolders(filter);
    refreshNotes(m_currentNoteId);
    setStatusMessage(QStringLiteral("已创建分组“%1”").arg(name));
}

void MainWindow::renameSelectedFolder()
{
    const qint64 filter = selectedFolderFilter();
    const qint64 folderId = filter > 0
        ? filter
        : m_noteFolderCombo->currentData().toLongLong();
    if (folderId <= 0)
        return;

    const int filterIndex = m_folderFilter->findData(folderId);
    const int noteIndex = m_noteFolderCombo->findData(folderId);
    QString currentName = filterIndex >= 0
        ? m_folderFilter->itemText(filterIndex)
        : m_noteFolderCombo->itemText(noteIndex);
    for (const auto& folder : m_database->listFolders())
        if (folder.id == folderId) { currentName = folder.name; break; }

    bool accepted = false;
    const QString name = NocturneDialogs::getText(this,
                                               QStringLiteral("重命名分组"),
                                               QStringLiteral("分组名称"),
                                               QLineEdit::Normal,
                                               currentName,
                                               &accepted).simplified();
    if (!accepted || name.isEmpty() || name == currentName)
        return;

    QString error;
    if (!m_database->renameFolder(folderId, name, &error)) {
        setStatusMessage(databaseErrorText(QStringLiteral("重命名分组失败"), error), true);
        return;
    }
    refreshFolders(filter);
    refreshNotes(m_currentNoteId);
    setStatusMessage(QStringLiteral("分组已重命名为“%1”").arg(name));
}

void MainWindow::deleteSelectedFolder()
{
    const qint64 filter = selectedFolderFilter();
    const qint64 folderId = filter > 0
        ? filter
        : m_noteFolderCombo->currentData().toLongLong();
    if (folderId <= 0)
        return;

    const int filterIndex = m_folderFilter->findData(folderId);
    const int noteIndex = m_noteFolderCombo->findData(folderId);
    const QString name = filterIndex >= 0
        ? m_folderFilter->itemText(filterIndex)
        : m_noteFolderCombo->itemText(noteIndex);
    if (NocturneDialogs::question(
            this,
            QStringLiteral("删除分组"),
            QStringLiteral("删除分组“%1”？\n其中的笔记会移到“未分组”，不会被删除。")
                .arg(name),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    QString error;
    if (!m_database->deleteFolder(folderId, &error)) {
        setStatusMessage(databaseErrorText(QStringLiteral("删除分组失败"), error), true);
        return;
    }
    if (m_currentFolderId == folderId)
        m_currentFolderId = Database::UnfiledFolder;
    m_treeFolderId = Database::AllFolders;
    m_noteCache.clear();
    refreshFolders(filter == folderId ? Database::UnfiledFolder : filter);
    refreshNotes(m_currentNoteId);
    setStatusMessage(QStringLiteral("分组已删除，笔记已移到“未分组”"));
}

void MainWindow::moveCurrentNoteToSelectedFolder()
{
    if (m_loadingFolders || m_loadingNote || m_currentNoteId < 0
        || m_noteFolderCombo->currentIndex() < 0) {
        return;
    }

    const qint64 folderId = m_noteFolderCombo->currentData().toLongLong();
    if (folderId == m_currentFolderId)
        return;
    if (!saveCurrentNote(true)) {
        selectCurrentFolderInEditor();
        return;
    }

    QString error;
    if (!m_database->moveNoteToFolder(m_currentNoteId, folderId, &error)) {
        selectCurrentFolderInEditor();
        setStatusMessage(databaseErrorText(QStringLiteral("移动笔记失败"), error), true);
        return;
    }

    m_currentFolderId = folderId;
    m_treeFolderId = folderId;
    if (NoteRecord* cached = m_noteCache.object(m_currentNoteId))
        cached->folderId = folderId;
    refreshNotes(m_currentNoteId);
    setStatusMessage(folderId > 0 ? QStringLiteral("笔记已移动到所选分组")
                                  : QStringLiteral("笔记已移到“未分组”"));
}

void MainWindow::applyTodoMarkers()
{
    const QSignalBlocker blocker(m_editor);
    const bool modified = m_editor->document()->isModified();
    m_editor->setTodoStates(m_todoMarkers.value(m_currentNoteId));
    m_editor->document()->setModified(modified);
}

void MainWindow::refreshTodos()
{
    QString error;
    QList<TodoRecord> todos = m_database->listTodos(&error);
    if (!error.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("读取待办失败"), error), true);
        return;
    }

    // Keep in-text markers independent of the sidebar filter. The joined
    // folder id plus the existing tree avoid fetching every note in a project.
    m_todoMarkers.clear();
    for (const auto& todo : std::as_const(todos))
        if (todo.noteId > 0) m_todoMarkers[todo.noteId].insert(todo.anchor, todo.done);
    applyTodoMarkers();
    const qint64 folder = m_todoFolderFilter && m_todoFolderFilter->currentIndex() >= 0
        ? m_todoFolderFilter->currentData().toLongLong() : Database::AllFolders;
    if (folder != Database::AllFolders)
        todos.removeIf([&](const TodoRecord& todo) { return !m_noteList->inFolder(todo.noteFolderId, folder); });

    // Preserve selection, scroll position and active mouse gestures when the
    // user changes notes. Only replace the rows if their identities move.
    bool sameOrder = m_todoList->count() == todos.size();
    for (int i = 0; sameOrder && i < todos.size(); ++i)
        sameOrder = m_todoList->item(i)->data(Qt::UserRole).toLongLong() == todos.at(i).id;
    const QSignalBlocker blockList(m_todoList);
    if (!sameOrder) m_todoList->clear();
    int completed = 0;
    for (int i = 0; i < todos.size(); ++i) {
        const auto& todo = todos.at(i);
        auto* item = sameOrder ? m_todoList->item(i) : new QListWidgetItem(m_todoList);
        if (!sameOrder) {
            item->setData(Qt::UserRole, todo.id);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        }
        if (todo.done) ++completed;
        const Qt::CheckState state = todo.done ? Qt::Checked : Qt::Unchecked;
        if (sameOrder && item->checkState() == state && item->font().strikeOut() == todo.done
            && item->text() == todo.text && item->data(Qt::UserRole + 1).toLongLong() == todo.noteId
            && item->data(Qt::UserRole + 2).toString() == todo.anchor
            && item->data(Qt::UserRole + 3).toString() == todo.noteTitle)
            continue;
        item->setText(todo.text);
        item->setData(Qt::UserRole + 1, todo.noteId);
        item->setData(Qt::UserRole + 2, todo.anchor);
        item->setData(Qt::UserRole + 3, todo.noteTitle);
        item->setToolTip(todo.noteId > 0 ? QStringLiteral("来自：%1\n双击定位正文").arg(todo.noteTitle) : todo.text);
        item->setCheckState(state);
        QFont font = item->font();
        font.setStrikeOut(todo.done);
        item->setFont(font);
    }
    m_todoSummaryLabel->setText(todos.isEmpty() ? QStringLiteral("暂无待办，留一点空白。")
        : QStringLiteral("%1 / %2  已完成").arg(completed).arg(todos.size()));
    if (homeActive()) refreshHome();
    m_todoProgress->setRange(0, qMax(1, static_cast<int>(todos.size())));
    m_todoProgress->setValue(completed);
}

void MainWindow::addTodo()
{
    const QString text = m_todoInput->text().trimmed();
    if (text.isEmpty())
        return;
    QString error;
    if (m_database->createTodo(text, &error) <= 0) {
        setStatusMessage(databaseErrorText(QStringLiteral("添加待办失败"), error), true);
        return;
    }
    m_todoInput->clear();
    refreshTodos();
}

void MainWindow::clearCompletedTodos()
{
    QString error;
    if (!m_database->deleteCompletedTodos(&error)) {
        setStatusMessage(databaseErrorText(QStringLiteral("清理待办失败"), error), true);
        return;
    }
    refreshTodos();
}

void MainWindow::toggleBold()
{
    QTextCharFormat format;
    format.setFontWeight(m_editor->fontWeight() == QFont::Bold ? QFont::Normal : QFont::Bold);
    m_editor->mergeCurrentCharFormat(format);
}

void MainWindow::toggleItalic()
{
    QTextCharFormat format;
    format.setFontItalic(!m_editor->fontItalic());
    m_editor->mergeCurrentCharFormat(format);
}

void MainWindow::toggleUnderline()
{
    QTextCharFormat format;
    format.setFontUnderline(!m_editor->fontUnderline());
    m_editor->mergeCurrentCharFormat(format);
}

void MainWindow::applyHeading() { m_editor->applyHeadingLevel(1); }

void MainWindow::applyBodyStyle() { m_editor->applyHeadingLevel(0); }

void MainWindow::toggleList(bool numbered)
{
    QTextCursor cursor = m_editor->textCursor();
    cursor.beginEditBlock();
    if (cursor.currentList()) {
        QTextBlockFormat blockFormat = cursor.blockFormat();
        blockFormat.setObjectIndex(-1);
        cursor.setBlockFormat(blockFormat);
    } else {
        QTextListFormat listFormat;
        listFormat.setStyle(numbered ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
        listFormat.setIndent(cursor.blockFormat().indent() + 1);
        cursor.createList(listFormat);
    }
    cursor.endEditBlock();
    m_editor->setTextCursor(cursor);
}

void MainWindow::applyFontSize(const QString& text)
{
    bool ok = false;
    const qreal size = text.toDouble(&ok);
    if (!ok || size < 6 || size > 96 || !m_fontSizeCombo->hasFocus())
        return;
    QTextCharFormat format;
    format.setFontPointSize(size);
    m_editor->mergeCurrentCharFormat(format);
    m_editor->setFocus();
}

void MainWindow::pickTextColor()
{
    const QColor selected = NocturneDialogs::getColor(m_editor->textColor(), this, QStringLiteral("选择文字颜色"));
    if (!selected.isValid())
        return;
    QTextCharFormat format;
    format.setForeground(selected);
    m_editor->mergeCurrentCharFormat(format);
}

void MainWindow::chooseImages()
{
    const QStringList files = NocturneDialogs::getOpenFileNames(
        this,
        QStringLiteral("插入图片"),
        QString(),
        QStringLiteral("图片 (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
    insertImagesFromFiles(files);
}

void MainWindow::insertImagesFromFiles(const QStringList& files)
{
    for (const QString& file : files) {
        QImageReader reader(file);
        reader.setAutoTransform(true);
        const QSize sourceSize = reader.size();
        if (sourceSize.isValid()
            && (sourceSize.width() > kMaxStoredImageSide
                || sourceSize.height() > kMaxStoredImageSide)) {
            reader.setScaledSize(sourceSize.scaled(kMaxStoredImageSide,
                                                   kMaxStoredImageSide,
                                                   Qt::KeepAspectRatio));
        }
        QImage image = reader.read();
        if (image.isNull()) {
            setStatusMessage(QStringLiteral("无法读取图片 %1：%2")
                                 .arg(QFileInfo(file).fileName(), reader.errorString()),
                             true);
            continue;
        }
        insertImage(image, QFileInfo(file).completeBaseName());
    }
}

void MainWindow::insertImage(const QImage& original, const QString& sourceName)
{
    if (original.isNull() || m_currentNoteId < 0)
        return;

    QImage image = original;
    if (image.width() > kMaxStoredImageSide || image.height() > kMaxStoredImageSide) {
        image = image.scaled(kMaxStoredImageSide,
                             kMaxStoredImageSide,
                             Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    }

    QString error;
    const QString attachmentPath = saveImageAttachment(image, sourceName, &error);
    if (attachmentPath.isEmpty()) {
        setStatusMessage(databaseErrorText(QStringLiteral("图片保存失败"), error), true);
        return;
    }

    m_editor->insertLocalImage(QUrl::fromLocalFile(attachmentPath), image);
    setStatusMessage(QStringLiteral("已插入图片 · %1 × %2").arg(image.width()).arg(image.height()));
}

QString MainWindow::saveImageAttachment(const QImage& image,
                                        const QString& sourceName,
                                        QString* error)
{
    QDir dataDir(m_database->dataDirectory());
    if (ManagedStorage::hasPathLink(dataDir.filePath("attachments"))) {
        if (error) *error = QStringLiteral("附件目录不能使用链接或联接点");
        return {};
    }
    if (!dataDir.mkpath(QStringLiteral("attachments"))) {
        if (error)
            *error = QStringLiteral("无法创建附件目录");
        return QString();
    }
    if (!dataDir.cd(QStringLiteral("attachments"))) {
        if (error)
            *error = QStringLiteral("无法进入附件目录");
        return QString();
    }

    // Encode once at the PNG writer's normal lossless setting. Qt interprets
    // the compression setting on a 0..100 scale, not as a zlib level.
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "PNG");
    if (!writer.write(image)) {
        if (error) *error = writer.errorString();
        return {};
    }
    buffer.close();

    // The byte count only narrows the candidates. Reuse is allowed exclusively
    // for identical bytes in this library, never for an external source.
    const QString prefix = QStringLiteral("img-%1-").arg(png.size());
    const auto candidates = dataDir.entryInfoList({prefix + "*.png"},
                                                   QDir::Files | QDir::NoSymLinks, QDir::NoSort);
    for (const auto& candidate : candidates) {
        if (candidate.size() != png.size()) continue;
        QFile file(candidate.absoluteFilePath());
        if (file.open(QIODevice::ReadOnly) && file.read(png.size() + 1) == png)
            return candidate.absoluteFilePath();
    }

    QString base = sourceName;
    base.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_-]+")), QStringLiteral("-"));
    if (base.isEmpty())
        base = QStringLiteral("image");
    const QString name = QStringLiteral("%1-%2.png")
                             .arg(base.left(28), QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString path = dataDir.filePath(prefix + name);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return QString();
    }
    return path;
}

void MainWindow::cacheNote(const NoteRecord& note)
{
    const qsizetype characters = note.html.size() + note.plainText.size()
        + note.title.size() + note.excerpt.size();
    const int costKiB = std::max(1, static_cast<int>((characters * sizeof(QChar) + 1023) / 1024));
    m_noteCache.remove(note.id);
    m_noteCache.insert(note.id, new NoteRecord(note), costKiB);
}

void MainWindow::selectCurrentFolderInEditor()
{
    if (!m_noteFolderCombo)
        return;
    const QSignalBlocker blocker(m_noteFolderCombo);
    int index = m_noteFolderCombo->findData(m_currentFolderId);
    if (index < 0)
        index = m_noteFolderCombo->findData(Database::UnfiledFolder);
    m_noteFolderCombo->setCurrentIndex(index);
}

void MainWindow::suspendHeavyContent()
{
    if(m_starMap)m_starMap->releaseScene();
    if(m_pdfReader)m_pdfReader->suspend();
    if (m_styleLibrary) m_styleLibrary->suspendPreview();
    if (m_quitting || !m_editor)
        return;
    if(m_contentSuspended){if(m_indexRefreshTimer)m_indexRefreshTimer->stop();return;}
    if (!saveCurrentNote(true))
        return;

    rememberReadingPosition();
    m_saveTimer->stop();
    if(m_indexRefreshTimer)m_indexRefreshTimer->stop();
    m_noteCache.clear();
    m_loadingNote = true;
    m_editor->clear();
    m_sourceEditor->clear();m_sourceSnapshot.reset();MathSupport::clearCache();
    m_editor->document()->clearUndoRedoStacks();
    m_editor->document()->setModified(false);
    m_loadingNote = false;
    m_contentSuspended = true;
}

void MainWindow::resumeHeavyContent()
{
    if(!isVisible()||isMinimized()||m_quitting)return;
    ensureWorkspace();
    if(m_indexRefreshTimer&&!m_indexRefreshTimer->isActive())m_indexRefreshTimer->start();
    if (m_listRefreshPending) {
        m_listRefreshPending = false;
        refreshNotes(m_currentNoteId, m_searchEdit->text().trimmed().isEmpty()
            ? NotebookTree::Refresh::Preserve : NotebookTree::Refresh::Search);
    }
    if(m_graphActive){refreshStarMap();return;}
    if(m_pdfReader&&!isMinimized())m_pdfReader->resume();
    if (m_styleLibrary && !isMinimized()) m_styleLibrary->resumePreview();
    if (!m_contentSuspended)
        return;
    if (m_currentNoteId > 0)
        loadNote(m_currentNoteId);
    m_contentSuspended = false;
}

StickyNoteWindow* MainWindow::openSticky(qint64 noteId, bool activate)
{
    saveCurrentNote(true);

    if (noteId > 0) {
        for (StickyNoteWindow* window : m_stickyWindows) {
            if (window && window->noteId() == noteId) {
                if (activate)
                    window->summon();
                return window;
            }
        }
    }

    auto* window = new StickyNoteWindow(m_database, noteId);
    m_stickyWindows.append(window);
    connect(window,&StickyNoteWindow::sourceRequested,this,[this](qint64 stickyId){
        const auto source=WorkspaceStore(*m_database).captureSource(stickyId);if(!source)return;
        showMainWindow();openNoteById(source->sourceNoteId);
        if(m_currentNoteId!=source->sourceNoteId)return;
        auto* document=m_bodyStack->currentIndex()==1?m_sourceEditor->document():m_editor->document();
        QTextCursor found(document);found.setPosition(std::clamp(source->position,0,document->characterCount()-1));
        found.setPosition(std::min(found.position()+int(source->text.size()),document->characterCount()-1),QTextCursor::KeepAnchor);
        if(found.selectedText().replace(QChar::ParagraphSeparator,'\n')!=source->text){found=document->find(source->text,0);if(!found.isNull() && !document->find(source->text,found).isNull())found=QTextCursor();}
        if(!found.isNull()){if(m_bodyStack->currentIndex()==1){m_sourceEditor->setTextCursor(found);m_sourceEditor->ensureCursorVisible();}else{m_editor->setTextCursor(found);m_editor->ensureCursorVisible();}}else setStatusMessage(QStringLiteral("已打开来源笔记；原选段已发生变化。"));
    });
    connect(window, &StickyNoteWindow::noteSaved, this,
            [this](qint64 savedNoteId) {
                m_noteCache.remove(savedNoteId);
                if (!m_workspaceStack || !isVisible() || isMinimized() || m_contentSuspended) {
                    m_listRefreshPending = true;
                    return;
                }
                refreshNotes(m_currentNoteId, NotebookTree::Refresh::Preserve);
            });
    connect(window, &QObject::destroyed, this,
            [this, window] { m_stickyWindows.removeOne(window); });
    if (activate)
        window->summon();
    return window;
}

void MainWindow::restorePinnedStickies()
{
    QSettings settings;
    settings.beginGroup("stickyNotes");
    const auto groups = settings.childGroups();
    for (const auto& group : groups) {
        const auto id = group.toLongLong();
        if (id <= 0 || QString::number(id) != group) continue;
        const auto base = group + '/';
        if (settings.value(base + QStringLiteral("open"), false).toBool()
            && settings.value(base + QStringLiteral("pinned"), true).toBool()) {
            QString error;
            const auto note = m_database->note(id, &error);
            if (!error.isEmpty())
                setStatusMessage(databaseErrorText(QStringLiteral("恢复桌面便签失败"), error), true);
            if (!note || note->kind != "sticky") continue;
            auto* sticky=openSticky(id,false);
            if(qApp->property("backgroundLaunch").toBool()){
                sticky->setAttribute(Qt::WA_ShowWithoutActivating);sticky->show();
            }else sticky->summon();
        }
    }
}

void MainWindow::summonSticky()
{
    if(m_quitting)return;
    openSticky();
}

void MainWindow::showMainWindow()
{
    if(m_quitting)return;
    ensureWorkspace();
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
    queueWorkspaceResume();
}

void MainWindow::queueWorkspaceResume()
{
    if ((!m_workspaceStack || m_contentSuspended || m_listRefreshPending) && !m_resumeQueued) {
        m_resumeQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_resumeQueued = false;
            resumeHeavyContent();
        });
    }
}

void MainWindow::scheduleAutomaticBackup()
{
    // Give startup, note loading and pinned-sticky restoration priority. The actual
    // snapshot and attachment copy run on their own thread.
    QTimer::singleShot(5000, this, [this] {
        if (m_quitting
            || property("suppressTrayNotifications").toBool()
            || qApp->organizationName() == QStringLiteral("FeatherNoteTests")) {
            return;
        }
        startBackup(true);
    });
}

void MainWindow::startBackup(bool automatic)
{
    if (m_quitting)
        return;
    if (m_spaceThread) {
        if (automatic) scheduleAutomaticBackup();
        else setStatusMessage(QStringLiteral("正在整理空间，请稍后再备份"), true);
        return;
    }
    if (automatic
        && BackupManager(m_database->dataDirectory())
               .hasAutomaticBackupForDate(QDate::currentDate())) {
        return;
    }
    if (m_backupThread) {
        if (!automatic)
            setStatusMessage(QStringLiteral("已有备份正在进行，请稍候"), true);
        return;
    }
    if (!saveCurrentNote(true))
        return;
    for (StickyNoteWindow* window : m_stickyWindows) {
        if (window)
            window->flushSave();
    }

    setStatusMessage(automatic ? QStringLiteral("正在建立今日自动备份…")
                               : QStringLiteral("正在备份本地资料…"));
    const QString dataDirectory = m_database->dataDirectory();
    auto result = std::make_shared<BackupResult>();
    QThread* thread = QThread::create([dataDirectory, automatic, result] {
        BackupManager manager(dataDirectory);
        *result = manager.create(automatic ? BackupKind::Automatic
                                           : BackupKind::Manual);
    });
    m_backupThread = thread;
    connect(thread, &QThread::finished, this,
            [this, thread, result, automatic] {
                if (m_backupThread == thread)
                    m_backupThread = nullptr;
                thread->deleteLater();

                if (!result->success) {
                    setStatusMessage(
                        QStringLiteral("备份失败：%1").arg(result->error), true);
                } else if (result->created) {
                    const QString cleaned = QDir::toNativeSeparators(result->directory);
                    setStatusMessage(
                        result->removedOldBackups > 0
                            ? QStringLiteral("备份完成，并清理 %1 份过期备份")
                                  .arg(result->removedOldBackups)
                            : QStringLiteral("备份完成"));
                    if (!automatic && !m_quitAfterBackup && isVisible()) {
                        QString detail = QStringLiteral("夜航已建立可独立恢复的本地备份：\n%1").arg(cleaned);
                        if (result->savedBytes > 0)
                            detail += QStringLiteral("\n无损压缩节省约 %1。").arg(QLocale().formattedDataSize(result->savedBytes));
                        if (result->compressionSkipped > 0)
                            detail += QStringLiteral("\n%1 项未压缩，已保留原文件。").arg(result->compressionSkipped);
                        NocturneDialogs::information(
                            this,
                            QStringLiteral("备份完成"),
                            detail);
                    }
                } else {
                    setStatusMessage(QStringLiteral("今日自动备份已经就绪"));
                }

                if (m_quitAfterBackup) {
                    if (m_trayIcon)
                        m_trayIcon->hide();
                    qApp->quit();
                }
            });
    thread->start(QThread::LowPriority);
}

void MainWindow::openBackupDirectory()
{
    const QString directory = BackupManager(m_database->dataDirectory()).backupRoot();
    if (!QDir().mkpath(directory)
        || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
        setStatusMessage(QStringLiteral("无法打开备份目录"), true);
    }
}

void MainWindow::requestQuit()
{
    if (m_styleLibrary && !m_styleLibrary->prepareToLeave()) return;
    QString reason;if(!saveForShutdown(&reason)){setStatusMessage(reason,true);return;}
    finishQuit();
}
bool MainWindow::saveForShutdown(QString* reason)
{
    if(m_styleLibrary&&!m_styleLibrary->flushPendingEdits()){
        *reason=QStringLiteral("网页说明保存失败，编辑内容已保留，未退出。");return false;}
    if(!saveCurrentNote(true)){*reason=m_saveStateLabel->text();return false;}
    for(auto* sticky:m_stickyWindows)if(sticky&&!sticky->flushSave()){
        *reason=QStringLiteral("有便签保存失败，已保留窗口和编辑，未退出。");return false;}
    rememberReadingPosition();
    QSettings settings;settings.setValue("main/geometry",saveGeometry());settings.sync();
    if(settings.status()!=QSettings::NoError){*reason=QStringLiteral("窗口与阅读位置设置保存失败，未退出。");return false;}
    return true;
}
QJsonObject MainWindow::maintenanceRequest(const QString& action)
{
    QJsonObject reply{{"ok",true},{"pid",QCoreApplication::applicationPid()},
        {"executable",QCoreApplication::applicationFilePath()},{"dataDirectory",m_database->dataDirectory()},
        {"state",m_quitting?"exiting":"running"},{"version",QCoreApplication::applicationVersion()}};
    if(action=="status"||m_quitting)return reply;
    if(action!="save"&&action!="quit-for-update")return {{"ok",false},{"code","invalid_request"}};
    if(QApplication::activeModalWidget()||m_sourceRefresh||m_backupThread||m_spaceThread){
        reply.insert("ok",false);reply.insert("code","busy");reply.insert("retryable",true);
        reply.insert("reason",QStringLiteral("仍有对话框、目录刷新、备份或空间整理正在进行，未退出。"));return reply;}
    QString reason;
    if(!saveForShutdown(&reason)){
        reply.insert("ok",false);reply.insert("code","save_failed");reply.insert("retryable",false);reply.insert("reason",reason);return reply;}
    reply.insert("state",action=="save"?"saved":"exiting");
    if(action=="quit-for-update"){
        m_quitting=true;setEnabled(false);for(auto* sticky:m_stickyWindows)if(sticky)sticky->setEnabled(false);
        QTimer::singleShot(200,this,&MainWindow::finishQuit);
    }
    return reply;
}
void MainWindow::finishQuit()
{
    m_quitting = true;
    if (m_trayIcon)
        m_trayIcon->hide();
    QSettings settings;
    settings.setValue(QStringLiteral("main/geometry"), saveGeometry());
    if (m_backupThread) {
        m_quitAfterBackup = true;
        hide();
        return;
    }
    qApp->quit();
}

void MainWindow::toggleMaximized()
{
    isMaximized() ? showNormal() : showMaximized();
}

void MainWindow::updateWindowChrome()
{
    if (!m_maximizeButton)
        return;
    const bool maximized = isMaximized();
    NocturneUi::setGlyph(m_maximizeButton, maximized ? NocturneUi::Glyph::Restore : NocturneUi::Glyph::Maximize);
    m_maximizeButton->setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
}

void MainWindow::updateFormatControls()
{
    if (!m_editor)
        return;
    if (m_headingButton) {
        const int level = m_editor->textCursor().blockFormat().headingLevel();
        m_headingButton->setText(level ? QStringLiteral("H%1").arg(level) : QStringLiteral("H"));
    }
    const Qt::Alignment alignment = m_editor->currentAlignment();
    if (m_alignLeftButton) m_alignLeftButton->setChecked(alignment.testFlag(Qt::AlignLeft));
    if (m_alignCenterButton) m_alignCenterButton->setChecked(alignment.testFlag(Qt::AlignHCenter));
    if (m_alignRightButton) m_alignRightButton->setChecked(alignment.testFlag(Qt::AlignRight));
    const QTextCharFormat format = m_editor->currentCharFormat();
    const QSignalBlocker boldBlocker(m_boldButton);
    const QSignalBlocker italicBlocker(m_italicButton);
    const QSignalBlocker underlineBlocker(m_underlineButton);
    const QSignalBlocker sizeBlocker(m_fontSizeCombo);
    m_boldButton->setChecked(format.fontWeight() >= QFont::Bold);
    m_italicButton->setChecked(format.fontItalic());
    m_underlineButton->setChecked(format.fontUnderline());
    const qreal size = format.fontPointSize() > 0 ? format.fontPointSize() : 12;
    m_fontSizeCombo->setCurrentText(QString::number(size, 'f', size == qRound(size) ? 0 : 1));
}

void MainWindow::setStatusMessage(const QString& message, bool warning)
{
    if (!m_saveStateLabel) {
        if (warning || !m_pendingWarning) {
            m_pendingStatus = message;
            m_pendingWarning = warning;
        }
        return;
    }
    m_saveStateLabel->setText(message);
    m_saveStateLabel->setToolTip(message);
    m_saveStateLabel->setStyleSheet(warning ? QStringLiteral("color: #D5847D;") : QString());
}

void MainWindow::showEvent(QShowEvent* event)
{
    if (!isMinimized())
        ensureWorkspace();
    QMainWindow::showEvent(event);
    if (!isMinimized())
        queueWorkspaceResume();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        updateWindowChrome();
        if (isMinimized()) {
            QTimer::singleShot(250, this, [this] {
                if (isMinimized())
                    suspendHeavyContent();
            });
        } else if (isVisible()) {
            queueWorkspaceResume();
        }
    }
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
    if (WindowChrome::handleNativeHitTest(this, message, result))
        return true;
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if(!saveCurrentNote(true)){event->ignore();return;}
    rememberReadingPosition();
    QSettings settings;
    settings.setValue(QStringLiteral("main/geometry"), saveGeometry());

    if (m_quitting || !m_trayIcon || !m_trayIcon->isVisible()) {
        m_quitting = true;
        event->accept();
        qApp->quit();
        return;
    }

    hide();
    suspendHeavyContent();
    event->ignore();
    if (!m_trayHintShown
        && !property("suppressTrayNotifications").toBool()) {
        m_trayIcon->showMessage(QStringLiteral("夜航仍在后台"),
                                QStringLiteral("按 %1 可随时新建桌面便签。")
                                    .arg(globalHotkeyText()),
                                QSystemTrayIcon::Information,
                                2500);
        m_trayHintShown = true;
    }
}

bool MainWindow::deleteSingleTodo(qint64 todoId)
{
    if (!saveCurrentNote()) return false;
    QString error;
    if (!m_database->deleteTodo(todoId, &error)) { setStatusMessage(error, true); return false; }
    refreshTodos();
    setStatusMessage(QStringLiteral("已删除这条待办，正文保留。"));
    return true;
}

void MainWindow::showTodoContextMenu(const QPoint& position)
{
    auto* item = m_todoList->itemAt(position);
    if (!item) return;
    const qint64 id = item->data(Qt::UserRole).toLongLong();
    const qint64 noteId = item->data(Qt::UserRole + 1).toLongLong();
    const QString anchor = item->data(Qt::UserRole + 2).toString();
    const bool done = item->checkState() == Qt::Checked;
    m_todoList->setCurrentItem(item);
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("todoContextMenu"));
    auto* details = menu.addAction(QStringLiteral("查看明细"));
    auto* toggle = menu.addAction(done ? QStringLiteral("恢复为待办") : QStringLiteral("标记完成"));
    QAction* source = noteId > 0 ? menu.addAction(QStringLiteral("定位正文")) : nullptr;
    menu.addSeparator();
    auto* remove = menu.addAction(QStringLiteral("删除这条待办"));
    remove->setObjectName(QStringLiteral("todoDeleteAction"));
    remove->setToolTip(QStringLiteral("仅删除待办，保留笔记正文"));
    NocturneUi::dressMenu(&menu);
    const auto* chosen = menu.exec(m_todoList->viewport()->mapToGlobal(position));
    if (chosen == details) showTodoDetails(id);
    else if (chosen == remove) deleteSingleTodo(id);
    else if (source && chosen == source) navigateToTodo(noteId, anchor);
    else if (chosen == toggle) {
        QString error;
        if (!m_database->updateTodoDone(id, !done, &error)) setStatusMessage(error, true);
        refreshTodos();
    }
}

void MainWindow::showTodoDetails(qint64 todoId)
{
    if (!saveCurrentNote()) return;
    std::optional<TodoRecord> record;
    for (const auto& todo : m_database->listTodos()) if (todo.id == todoId) { record = todo; break; }
    if (!record) { setStatusMessage(QStringLiteral("这条待办已不存在。")); return; }
    const TodoRecord todo = *record;
    NocturneDialog dialog(this);
    dialog.setObjectName(QStringLiteral("todoDetailsDialog"));
    dialog.setWindowTitle(QStringLiteral("待办明细 · 夜航"));
    dialog.resize(560, 420);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(16);
    auto* heading = new QLabel(QStringLiteral("待办明细"), dialog.body());
    heading->setObjectName(QStringLiteral("dialogHeading"));
    layout->addWidget(heading);
    bool done = todo.done;
    auto* status = new QLabel(done ? QStringLiteral("状态：已完成") : QStringLiteral("状态：未完成"), dialog.body());
    status->setObjectName(QStringLiteral("todoDetailStatus"));
    layout->addWidget(status);
    auto* content = new QTextEdit(dialog.body());
    content->setObjectName(QStringLiteral("todoDetailText"));
    content->setReadOnly(true);
    content->setPlainText(todo.text);
    content->setMinimumHeight(130);
    layout->addWidget(content, 1);
    QString origin = QStringLiteral("来源：独立待办");
    if (todo.noteId > 0) {
        origin = QStringLiteral("来源笔记：%1").arg(todo.noteTitle);
        if (const auto note = m_database->note(todo.noteId); note) {
            origin += QStringLiteral("\n目录：%1").arg(
                note->folderId > 0 ? folderPaths(m_database->listFolders()).value(note->folderId) : QStringLiteral("未分组"));
        }
    }
    auto* sourceLabel = new QLabel(origin, dialog.body());
    sourceLabel->setObjectName(QStringLiteral("todoDetailSource"));
    sourceLabel->setWordWrap(true);
    sourceLabel->setTextFormat(Qt::PlainText);
    sourceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(sourceLabel);
    auto* buttons = new QHBoxLayout;
    auto* remove = new QPushButton(QStringLiteral("删除待办"), dialog.body());
    remove->setObjectName(QStringLiteral("todoDetailDelete"));
    remove->setToolTip(QStringLiteral("仅删除这条待办，笔记正文保留"));
    buttons->addWidget(remove);
    buttons->addStretch();
    bool goToSource = false;
    if (todo.noteId > 0) {
        auto* locate = new QPushButton(QStringLiteral("返回正文"), dialog.body());
        locate->setObjectName(QStringLiteral("todoDetailLocate"));
        buttons->addWidget(locate);
        connect(locate, &QPushButton::clicked, &dialog, [&] { goToSource = true; dialog.accept(); });
    }
    auto* toggle = new QPushButton(done ? QStringLiteral("恢复为待办") : QStringLiteral("标记完成"), dialog.body());
    toggle->setObjectName(QStringLiteral("todoDetailToggle"));
    buttons->addWidget(toggle);
    auto* close = new QPushButton(QStringLiteral("关闭"), dialog.body());
    close->setObjectName(QStringLiteral("todoDetailClose"));
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (deleteSingleTodo(todo.id)) dialog.accept();
        else status->setText(QStringLiteral("删除失败，请查看主窗口保存提示。"));
    });
    connect(toggle, &QPushButton::clicked, &dialog, [&] {
        QString error;
        if (!m_database->updateTodoDone(todo.id, !done, &error)) { status->setText(error); return; }
        done = !done;
        status->setText(done ? QStringLiteral("状态：已完成") : QStringLiteral("状态：未完成"));
        toggle->setText(done ? QStringLiteral("恢复为待办") : QStringLiteral("标记完成"));
        refreshTodos();
    });
    dialog.exec();
    if (goToSource) navigateToTodo(todo.noteId, todo.anchor);
}

#include "Appearance.h"
#include "MainWindow.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "SkyPaint.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
using namespace NocturneUi;

void drawLayout(QPainter& pen, const QRect& box, const LayoutProfile& design)
{
    const auto& t = theme();
    pen.save();
    pen.translate(box.topLeft());
    pen.scale(box.width()/192.,box.height()/94.);
    pen.setRenderHint(QPainter::Antialiasing);
    QPainterPath mask;
    mask.addRoundedRect(0,0,192,94,7,7);
    pen.setClipPath(mask);
    auto bar = [&](qreal x, qreal y, qreal w, qreal h, const QColor& color) {
        pen.fillRect(QRectF(x,y,w,h),color);
    };
    auto dot = [&](qreal x, qreal y, qreal r, const QColor& color) {
        pen.setPen(Qt::NoPen); pen.setBrush(color); pen.drawEllipse(QPointF(x,y),r,r);
    };
    const bool desk = design.id == "desk", reading = design.id == "reading";
    const int rail = reading && !design.directory ? 0 : 11;
    const int sidebar = design.directory ? qRound(design.navigationWidth*.145) : 0;
    const int tasks = desk ? 36 : 0;
    bar(0,0,192,94,t.rail);
    if (sidebar && design.landscape) {
        // Drawn from the same scene as the window, at a third of its size.
        pen.save();
        pen.translate(0,54);
        pen.scale((rail+sidebar)/330.,40/236.);
        paintHorizon(pen,QRect(0,0,330,236),design.landscape);
        pen.restore();
    }
    dot(6,5.5,2,t.primary);
    pen.setBrush(t.paper); pen.setPen(Qt::NoPen);
    pen.drawRoundedRect(QRectF(78,3,36,5),2,2);
    for (int i=0;i<3;++i) bar(170+i*7,5,3,1,t.muted);
    if (rail) for (int i=0;i<4;++i) dot(6,17+i*9,1.5,t.muted);
    if (sidebar) {
        const int bottom = design.landscape ? 54 : 88, step = design.compact ? 6 : 8;
        bar(rail+4,15,9,3,t.heading);
        int i = 0;
        for (int y=26;y<bottom;y+=step,++i) {
            if (i==1) dot(rail+5,y+.5,1.5,t.accent); else dot(rail+5,y+.5,1,t.muted);
            bar(rail+10,y,(i%2?sidebar-20:sidebar-15),1.5,i==1?t.heading:t.muted);
        }
    }
    const int left = rail+sidebar ? rail+sidebar : 4;
    const int sheet = 192-left-tasks-(tasks?0:4);
    pen.setPen(Qt::NoPen);
    pen.setBrush(t.paper);
    pen.drawRoundedRect(QRectF(left,11,sheet,79),4,4);
    if (tasks) {
        bar(160,15,10,3,t.heading);
        for (int i=0;i<5;++i) {
            pen.setBrush(Qt::NoBrush); pen.setPen(QPen(t.muted,.8));
            pen.drawEllipse(QPointF(162,27+9*i),1.8,1.8);
            bar(167,26.4+9*i,i%2?20:14,1.3,t.muted);
        }
    }
    const int w = qMin(sheet-(design.compact?10:18),qRound(design.writingWidth*.115));
    const int x = left+(sheet-w)/2;
    const int y = desk && design.formatting ? 32 : 23;
    bar(reading?x+(w-34)/2.:x,y,34,4.5,t.heading);
    if (reading) dot(x+w/2.,y+11,1.8,t.star);
    for (int i=0;i<(design.compact?6:4);++i)
        bar(x,y+17+6.5*i,i==3?w-25:i%2?w-8:w,1.4,t.muted);
    if (design.formatting) {
        const int top = desk?17:77;
        if (!desk) {
            pen.setBrush(t.panel); pen.setPen(QPen(t.border,.8));
            pen.drawRoundedRect(QRectF(left+(sheet-74)/2.,top,74,9),4,4);
        } else bar(left,27,sheet,.8,t.border);
        const qreal start = desk ? left+6 : left+(sheet-74)/2.+6;
        for (int i=0;i<8;++i) bar(start+8*i,top+(desk?2:3.7),3.5,2,t.muted);
    }
    pen.restore();
}

class AppearanceSwitch final : public QCheckBox
{
public:
    using QCheckBox::QCheckBox;
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text())+46,28}; }
protected:
    bool hitButton(const QPoint& pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const int y = height()/2;
        p.setBrush(isChecked()?t.primary:t.border);
        p.setPen(hasFocus() || underMouse()?QPen(t.text):QPen(Qt::NoPen));
        p.drawRoundedRect(QRectF(1,y-9,32,18),9,9);
        p.setBrush(isChecked()?t.primaryText:t.muted);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(isChecked()?24:10,y),6,6);
        p.setPen(t.text);
        p.drawText(rect().adjusted(41,0,0,0),Qt::AlignVCenter|Qt::AlignLeft,text());
    }
};

class Choice final : public QAbstractButton
{
public:
    Choice(QWidget* parent, const LayoutProfile& design, const QString& hint)
        : QAbstractButton(parent), m_design(&design), m_hint(hint)
    {
        setObjectName("design_"+design.id);
        setText(layoutTitle(design.id));
        setAccessibleDescription(hint);
        prepare(148);
    }
    Choice(QWidget* parent, const Theme& palette)
        : QAbstractButton(parent), m_palette(palette)
    {
        setObjectName("swatch_"+palette.id);
        setText(palette.name.section(" · ",0,0));
        setToolTip(palette.name);
        prepare(46);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const auto outline = isChecked() ? t.accent : hasFocus() || underMouse() ? t.muted : t.border;
        p.setPen(QPen(outline,hasFocus()?2:1));
        p.setBrush(isChecked()?t.selected:underMouse()?t.hover:t.panel);
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),10,10);
        auto label = [&](const QString& text, const QRect& rect, const QColor& ink, int size, bool bold=false) {
            QFont font(sansFamily());
            font.setBold(bold);
            font.setPixelSize(size);
            p.setFont(font);
            p.setPen(ink);
            p.drawText(rect,Qt::AlignLeft | Qt::AlignVCenter,text);
        };
        if (!m_design) {
            p.setPen(Qt::NoPen);
            const bool small = width() < 128;
            const int r = small ? 7 : 9;
            int x = small ? 15 : 23;
            for (const auto& tone : {m_palette.glow,m_palette.star,m_palette.accent}) {
                p.setBrush(tone);
                p.drawEllipse(QPoint(x,23),r,r);
                x += r+3;
            }
            label(text(),QRect(x+4,0,width()-x-4,height()),t.text,13);
        } else {
            drawLayout(p,QRect(10,10,width()-20,80),*m_design);
            label(text(),QRect(13,94,width()-26,23),t.heading,15,true);
            label(m_hint,QRect(13,118,width()-26,19),t.muted,12);
        }
        if (isChecked()) {
            const QPoint at(width()-(width()<128?14:21),m_design?106:height()/2);
            p.setPen(QPen(t.accent,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            QPainterPath tick;
            tick.moveTo(at+QPoint(-5,0));
            tick.lineTo(at+QPoint(-1,4));
            tick.lineTo(at+QPoint(6,-4));
            p.drawPath(tick);
        }
    }
private:
    void prepare(int h)
    {
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFixedHeight(h);
        setCursor(Qt::PointingHandCursor);
    }
    const LayoutProfile* m_design = nullptr;
    QString m_hint;
    Theme m_palette;
};
}

void MainWindow::chooseLayout(const QString& id)
{
    if (id == NocturneUi::profile().id) return;
    m_searchRevealed = false;
    m_narrowTodoOverride = false;
    NocturneUi::setProfile(NocturneUi::readLayout(id));
    QSettings().setValue("appearance/layout", NocturneUi::profile().id);
    applyTheme();
}

void MainWindow::showAppearance()
{
    using namespace NocturneUi;
    const auto original = profile();
    const auto screenSize = screen()->availableGeometry().size();
    const QString oldColor = theme().id;
    const bool oldReveal = m_searchRevealed, oldOverride = m_narrowTodoOverride;
    QMap<QString,LayoutProfile> designs;
    for (const auto& id : layoutIds()) designs.insert(id,readLayout(id));
    designs[original.id] = original;
    QString layout = original.id;
    QString color = oldColor;

    NocturneDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("外观"));
    dialog.setObjectName("appearanceDialog");
    auto* outer = new QVBoxLayout(dialog.body());
    outer->setContentsMargins(0,0,0,0);
    outer->setSpacing(0);
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setObjectName("designScroll");
    auto* contents = new QWidget;
    contents->setObjectName("designContents");
    scroll->setWidget(contents);
    outer->addWidget(scroll,1);
    auto* page = new QVBoxLayout(contents);
    page->setContentsMargins(24,18,24,12);
    page->setSpacing(10);
    auto section = [&](const QString& name, const QString& help) {
        auto* row = new QHBoxLayout;
        auto* title = new QLabel(name);
        title->setObjectName("designHeading");
        row->addWidget(title);
        row->addStretch();
        auto* hint = new QLabel(help);
        hint->setObjectName("mutedLabel");
        row->addWidget(hint);
        page->addLayout(row);
    };
    section(QStringLiteral("布局"),QStringLiteral("即时预览，取消后恢复原样"));
    auto* cards = new QHBoxLayout;
    auto* layouts = new QButtonGroup(&dialog);
    auto* palettes = new QButtonGroup(&dialog);
    const QStringList hints{"海面星空与航线目录", "只留一页纸", "目录、正文与待办并排"};
    for (int i=0;i<layoutIds().size();++i) {
        const auto& id = layoutIds()[i];
        auto* choice = new Choice(contents,designs[id],hints[i]);
        choice->setProperty("designId",id);
        layouts->addButton(choice);
        cards->addWidget(choice,1);
    }
    page->addLayout(cards);
    page->addSpacing(3);
    section(QStringLiteral("配色"),QStringLiteral("所有布局共用"));
    auto* swatches = new QGridLayout;
    const int swatchColumns = screenSize.width() < 500 ? 2 : 5;
    auto fillSwatches = [&,swatches] {
        for (auto* old : palettes->buttons()) { palettes->removeButton(old); old->hide(); old->deleteLater(); }
        int index = 0;
        for (const auto& t : availableThemes()) {
            auto* choice = new Choice(contents,t);
            palettes->addButton(choice);
            choice->setProperty("designId",t.id);
            swatches->addWidget(choice,index/swatchColumns,index%swatchColumns);
            ++index;
        }
    };
    fillSwatches();
    page->addLayout(swatches);
    auto* files = new QHBoxLayout;
    files->setSpacing(20);
    auto* create = new QPushButton(QStringLiteral("从当前配色新建…"));
    create->setObjectName("createThemeFile");
    auto* folder = new QPushButton(QStringLiteral("打开配色文件夹"));
    folder->setObjectName("openThemeFolder");
    for (auto* button : {create,folder}) {
        button->setProperty("textAction",true);
        button->setAutoDefault(false);
        files->addWidget(button);
    }
    files->addStretch();
    page->addLayout(files);
    auto* fileNote = new QLabel;
    fileNote->setObjectName("mutedLabel");
    fileNote->setWordWrap(true);
    fileNote->hide();
    page->addWidget(fileNote);
    page->addSpacing(3);
    section(QStringLiteral("自定义"),QStringLiteral("每套布局单独记忆"));
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1,1);
    page->addLayout(grid);
    auto refreshCard = [&] {
        if (auto* card = layouts->checkedButton()) card->update();
    };
    bool syncing = false;
    auto slider = [&](const QString& name, const QString& key, int low, int high, int LayoutProfile::*field) {
        const int row = grid->rowCount();
        auto* control = new QSlider(Qt::Horizontal);
        control->setObjectName(key);
        control->setAccessibleName(name);
        control->setRange(low,high);
        control->setMinimumHeight(24);
        control->setPageStep(10);
        auto* value = new QLabel;
        value->setText(QString::number(low)+(field == &LayoutProfile::landscape ? "%" : " px"));
        value->setObjectName("designValue");
        value->setFixedWidth(65);
        value->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
        grid->addWidget(new QLabel(name),row,0);
        grid->addWidget(control,row,1);
        grid->addWidget(value,row,2);
        connect(control,&QSlider::valueChanged,&dialog,[&,value,field](int n) {
            value->setText(QString::number(n)+(field == &LayoutProfile::landscape ? "%" : " px"));
            if (syncing) return;
            designs[layout].*field = n;
            refreshCard();
            setProfile(designs[layout]);
            updateAdaptiveLayout();
            if (field == &LayoutProfile::landscape) {
                for (auto* window : QApplication::topLevelWidgets()) window->update();
            }
        });
        return control;
    };
    auto* width = slider("书写区最大宽度","writingWidth",minPage,maxPage,&LayoutProfile::writingWidth);
    auto* directory = slider("目录宽度","navigationWidth",minSidebar,maxSidebar,&LayoutProfile::navigationWidth);
    auto* landscape = slider("月光与星轨","landscapeIntensity",0,100,&LayoutProfile::landscape);
    auto* toggles = new QGridLayout;
    const int columns = screenSize.width() < 600 ? 2 : 4;
    int position = 0;
    page->addLayout(toggles);
    auto toggle = [&](const QString& title, const QString& key, bool LayoutProfile::*field) {
        auto* check = new AppearanceSwitch(title);
        check->setCursor(Qt::PointingHandCursor);
        check->setObjectName(key);
        connect(check,&QCheckBox::toggled,&dialog,[&,field](bool on) {
            if (syncing) return;
            designs[layout].*field = on;
            refreshCard();
            setProfile(designs[layout]);
            if (field == &LayoutProfile::directory) {
                m_searchRevealed = false;
                m_narrowTodoOverride = false;
                directory->setEnabled(on);
            }
            if (field == &LayoutProfile::compact || field == &LayoutProfile::serif)
                applyTheme();
            else updateAdaptiveLayout();
        });
        toggles->addWidget(check,position/columns,position%columns);
        ++position;
        return check;
    };
    auto* serif = toggle("衬线标题","serifTitles",&LayoutProfile::serif);
    auto* compact = toggle("紧凑间距","compactRows",&LayoutProfile::compact);
    auto* nav = toggle("显示目录","showDirectory",&LayoutProfile::directory);
    auto* tools = toggle("格式工具栏","showFormatting",&LayoutProfile::formatting);
    page->addStretch();

    auto* actions = new QHBoxLayout;
    actions->setSpacing(10);
    actions->setContentsMargins(24,12,24,16);
    auto* reset = new QPushButton(QStringLiteral("重置此布局"));
    reset->setObjectName("resetDesign");
    reset->setAutoDefault(false);
    actions->addWidget(reset);
    actions->addStretch();
    auto* cancel = new QPushButton(QStringLiteral("取消"));
    actions->addWidget(cancel);
    auto* save = new QPushButton(QStringLiteral("保存外观"));
    save->setDefault(true);
    save->setObjectName("saveDesign");
    save->setProperty("primaryAction",true);
    actions->addWidget(save);
    outer->addLayout(actions);
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(save,&QPushButton::clicked,&dialog,&QDialog::accept);

    auto sync = [&] {
        const QScopedValueRollback<bool> updating(syncing,true);
        const auto& p = designs[layout];
        for (auto* b : layouts->buttons()) b->setChecked(b->property("designId")==layout);
        for (auto* b : palettes->buttons()) b->setChecked(b->property("designId")==color);
        width->setValue(p.writingWidth);
        directory->setValue(p.navigationWidth);
        directory->setEnabled(p.directory);
        landscape->setValue(p.landscape);
        serif->setChecked(p.serif);
        compact->setChecked(p.compact);
        nav->setChecked(p.directory);
        tools->setChecked(p.formatting);
        refreshCard();
    };
    auto preview = [&] {
        m_searchRevealed = false;
        m_narrowTodoOverride = false;
        setProfile(designs[layout]);
        setTheme(color);
        applyTheme();
        sync();
    };
    connect(layouts,&QButtonGroup::buttonClicked,&dialog,[&](QAbstractButton* b) {
        layout = b->property("designId").toString();
        preview();
    });
    connect(palettes,&QButtonGroup::buttonClicked,&dialog,[&](QAbstractButton* b) {
        color = b->property("designId").toString();
        preview();
    });
    connect(reset,&QPushButton::clicked,&dialog,[&] {
        designs[layout] = defaultLayout(layout);
        preview();
    });
    // Saving a palette file updates the open window at once.
    const auto themePath = themeDirectory(m_database->dataDirectory());
    QFileSystemWatcher watcher;
    auto watch = [&] {
        if (!QFileInfo::exists(themePath)) return;
        watcher.addPath(themePath);
        for (const auto& file : QDir(themePath).entryInfoList({"*.json"},QDir::Files)) watcher.addPath(file.absoluteFilePath());
    };
    auto say = [&](const QString& text) { fileNote->setText(text); fileNote->setVisible(!text.isEmpty()); };
    auto reload = [&] {
        const auto problems = loadThemeFiles();
        fillSwatches();
        preview();
        watch();
        return problems.join('\n');
    };
    QTimer settle;
    settle.setSingleShot(true);
    settle.setInterval(250);
    connect(&settle,&QTimer::timeout,&dialog,[&] { say(reload()); });
    connect(&watcher,&QFileSystemWatcher::fileChanged,&settle,qOverload<>(&QTimer::start));
    connect(&watcher,&QFileSystemWatcher::directoryChanged,&settle,qOverload<>(&QTimer::start));
    watch();
    connect(folder,&QPushButton::clicked,&dialog,[&] {
        QDir().mkpath(themePath);
        watch();
        QDesktopServices::openUrl(QUrl::fromLocalFile(themePath));
    });
    connect(create,&QPushButton::clicked,&dialog,[&] {
        QString error;
        const auto file = writeThemeTemplate(m_database->dataDirectory(),theme(),&error);
        if (file.isEmpty()) { say(error); return; }
        color = "file-" + QFileInfo(file).completeBaseName();
        const auto problems = reload();
        say(problems.isEmpty() ? QStringLiteral("已建好 %1。用任意文本编辑器修改颜色并保存，这里会立即变化。").arg(QFileInfo(file).fileName()) : problems);
    });
    sync();
    dialog.resize(QSize(720,640).boundedTo(screenSize));
    if (dialog.exec()==QDialog::Accepted) {
        QSettings settings;
        settings.setValue("appearance/layout",layout);
        settings.setValue("appearance/theme",color);
        for (const auto& draft : std::as_const(designs)) writeLayout(draft);
    } else {
        m_searchRevealed = oldReveal;
        m_narrowTodoOverride = oldOverride;
        setProfile(original);
        setTheme(oldColor);
        applyTheme();
    }
}

void NocturneUi::paintLayout(QPainter& painter, const QRect& box, const LayoutProfile& design)
{
    drawLayout(painter, box, design);
}

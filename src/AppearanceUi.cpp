#include "Appearance.h"
#include "MainWindow.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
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
#include <QVBoxLayout>

namespace {
using namespace NocturneUi;

void drawLayout(QPainter& pen, const QRect& box, const LayoutProfile& design)
{
    const auto& t = theme();
    pen.save();
    pen.translate(box.topLeft());
    pen.scale(box.width()/192.,box.height()/94.);
    QPainterPath mask;
    mask.addRoundedRect(0,0,192,94,6,6);
    pen.setClipPath(mask);
    auto bar = [&](int x, int y, int w, int h, const QColor& color) {
        pen.fillRect(QRect(x,y,w,h),color);
    };
    const bool desk = design.id == "desk", reading = design.id == "reading";
    const int rail = reading && !design.directory ? 0 : 12;
    const int sidebar = design.directory ? qRound(design.navigationWidth*.15) : 0;
    bar(0,0,192,94,t.paper);
    bar(0,0,192,10,t.rail);
    if (rail) {
        bar(0,0,rail,94,t.rail);
        for (int i=0;i<5;++i) bar(4,5+i*11,4,4,i==0?t.accent:t.muted);
    }
    paintOrbits(pen,QRect(80,0,77,10),t.accent,design.landscape);
    for (int i=0;i<3;++i) bar(164+i*9,4,4,2,t.muted);
    if (sidebar) {
        bar(rail,10,sidebar,84,t.sidebar);
        bar(17,16,sidebar-10,5,t.selected);
        for (int y=26;y<(design.landscape?56:90);y+=design.compact?7:10)
            bar(18,y,y==26?sidebar-17:sidebar-11,2,y==26?t.accent:t.muted);
        paintHorizon(pen,QRect(rail,57,sidebar,37),t.sidebar,design.landscape);
    }
    if (desk) {
        bar(149,10,43,84,t.sidebar);
        bar(154,17,23,3,t.accent);
        for (int i=0;i<5;++i) {
            bar(154,27+9*i,3,3,i<2?t.accent:t.muted);
            bar(161,27+9*i,i%2?23:17,2,t.muted);
        }
    }
    const int available = (desk?149:192) - rail - sidebar;
    const int w = qMin(available-(design.compact?12:23),qRound(design.writingWidth*.115));
    const int x = rail+sidebar+(available-w)/2;
    const int y = desk && design.formatting ? 30 : 22;
    bar(reading?x+(w-39)/2:x,y,39,5,t.heading);
    for (int i=0;i<(design.compact?6:4);++i)
        bar(x,y+14+7*i,i==3?w-25:i%2?w-10:w,2,t.muted);
    if (design.formatting) {
        const int left = rail+sidebar+(desk?0:(available-81)/2), top = desk?10:77;
        bar(left,top,81,11,t.selected);
        for (int i=0;i<9;++i) bar(left+5+8*i,top+4,4,3,i==2?t.accent:t.muted);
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
        p.setBrush(isChecked()?t.accent:t.border);
        p.setPen(hasFocus() || underMouse()?QPen(t.text):QPen(Qt::NoPen));
        p.drawRoundedRect(QRectF(1,y-9,32,18),9,9);
        p.setBrush(isChecked()?t.accentText:t.muted);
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
            for (const auto& tone : {m_palette.rail,m_palette.muted,m_palette.accent}) {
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
    const QStringList hints{"月光与海岸", "静心读写", "多栏编辑"};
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
    const int swatchColumns = screenSize.width() < 500 ? 2 : 4;
    int swatchIndex = 0;
    for (const auto& t : availableThemes()) {
        auto* choice = new Choice(contents,t);
        palettes->addButton(choice);
        choice->setProperty("designId",t.id);
        swatches->addWidget(choice,swatchIndex/swatchColumns,swatchIndex%swatchColumns);
        ++swatchIndex;
    }
    page->addLayout(swatches);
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
    sync();
    dialog.resize(QSize(690,602).boundedTo(screenSize));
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

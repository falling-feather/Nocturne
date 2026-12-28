#include "HomeView.h"
#include "NocturneStyle.h"
#include "SkyPaint.h"

#include <QCheckBox>
#include <QDate>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
constexpr int Nights = 30;

QString dayText(const QDate& day)
{
    static const QStringList week{"一", "二", "三", "四", "五", "六", "日"};
    return QStringLiteral("%1月%2日 星期%3").arg(day.month()).arg(day.day()).arg(week[day.dayOfWeek() - 1]);
}
QString shortTime(const QDateTime& utc)
{
    const auto at = utc.toLocalTime();
    const auto today = QDate::currentDate();
    if (at.date() == today) return at.toString("HH:mm");
    if (at.date() == today.addDays(-1)) return QStringLiteral("昨天");
    if (at.date().year() == today.year()) return at.toString(QStringLiteral("M月d日"));
    return at.toString(QStringLiteral("yyyy年M月"));
}

class HomeRow final : public QPushButton
{
public:
    enum Kind { Note, Todo };
    HomeRow(Kind kind, const QString& title, const QString& detail, const QString& time, QWidget* parent)
        : QPushButton(parent), m_kind(kind), m_title(title.simplified()), m_detail(detail), m_time(time)
    {
        setObjectName("homeRow");
        setText(m_title);
        setAccessibleName(m_title);
        setAccessibleDescription(detail);
        setCheckable(kind == Todo);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(kind == Note ? 42 : 34);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        using namespace NocturneUi;
        const auto& t = theme();
        QStylePainter p(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        p.drawControl(QStyle::CE_PushButton, option);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF mark(17, height() / 2.);
        p.setBrush(Qt::NoBrush);
        if (m_kind == Note) {
            p.setPen(QPen(t.muted, 1.2));
            p.drawEllipse(mark, 3.2, 3.2);
        } else {
            p.setPen(QPen(isChecked() ? t.muted : t.text, 1.2));
            p.drawEllipse(mark, 7, 7);
            if (isChecked()) {
                p.setPen(QPen(t.success, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPolyline(QPolygonF{mark + QPointF(-3.6, 0), mark + QPointF(-1, 2.8), mark + QPointF(3.8, -3)});
            }
        }
        int right = width() - 12;
        QFont font(instrumentFamily());
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(t.muted);
        if (!m_time.isEmpty()) {
            p.drawText(QRect(right - 70, 0, 70, height()), Qt::AlignRight | Qt::AlignVCenter, m_time);
            right -= p.fontMetrics().horizontalAdvance(m_time) + 14;
        }
        font.setFamily(sansFamily());
        p.setFont(font);
        const auto detail = p.fontMetrics().elidedText(m_detail, Qt::ElideMiddle, std::max(0, (right - 36) * 2 / 5));
        if (!detail.isEmpty()) {
            const int w = p.fontMetrics().horizontalAdvance(detail) + 2;
            p.drawText(QRect(right - w, 0, w, height()), Qt::AlignVCenter, detail);
            right -= w + 14;
        }
        font.setPixelSize(m_kind == Note ? 15 : 14);
        font.setStrikeOut(isChecked());
        p.setFont(font);
        p.setPen(isChecked() ? t.muted : t.heading);
        p.drawText(QRect(36, 0, std::max(0, right - 36), height()), Qt::AlignVCenter,
                   p.fontMetrics().elidedText(m_title, Qt::ElideRight, std::max(0, right - 36)));
    }
private:
    Kind m_kind;
    QString m_title, m_detail, m_time;
};
}

class SkyDial final : public QWidget
{
public:
    struct Day { QDate date; int count = 0; qint64 note = 0; double elongation = 0; };
    std::function<void(qint64)> open;

    explicit SkyDial(QWidget* parent) : QWidget(parent), m_turn(new QVariantAnimation(this))
    {
        setObjectName("skyDial");
        setMouseTracking(true);
        setMinimumSize(300, 300);
        setAccessibleName(QStringLiteral("今夜星空与最近三十天的写作"));
        m_turn->setDuration(900);
        m_turn->setStartValue(46.);
        m_turn->setEndValue(0.);
        m_turn->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_turn, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { m_sweep = v.toDouble(); update(); });
    }
    void turn()
    {
        if (QSettings().value("appearance/starMapReducedMotion", false).toBool()) return;
        m_turn->start();
    }
    void stop() { m_turn->stop(); m_sweep = 0; m_sky = {}; }
    void refresh() { m_sky = {}; update(); }
    void setNotes(const QList<NoteSummary>& notes)
    {
        const auto today = QDate::currentDate();
        m_days.clear();
        for (int i = 0; i < Nights; ++i) {
            const auto date = today.addDays(-i);
            m_days.append({date, 0, 0, Sky::moon(QDateTime(date, QTime(21, 0))).elongation});
        }
        QHash<int, QDateTime> latest;
        for (const auto& note : notes) {
            const auto at = note.updatedAt.toLocalTime();
            const int ago = int(at.date().daysTo(today));
            if (ago < 0 || ago >= Nights) continue;
            auto& day = m_days[ago];
            ++day.count;
            if (!day.note || latest.value(ago) < at) { day.note = note.id; latest[ago] = at; }
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        using namespace NocturneUi;
        const auto& t = theme();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF c = centre();
        const qreal r = radius();
        const auto place = Sky::observer();
        const auto night = Sky::night(QDateTime::currentDateTime(), place);
        if (m_sweep > 0) paintZenith(p, c, r, night.moment, place, m_sweep);
        else {
            if (m_sky.isNull() || m_skySize != size() || m_skyTone != t.glow || m_skyInk != t.star) {
                m_skySize = size();
                m_skyTone = t.glow;
                m_skyInk = t.star;
                m_sky = QPixmap(size() * devicePixelRatioF());
                m_sky.setDevicePixelRatio(devicePixelRatioF());
                m_sky.fill(Qt::transparent);
                QPainter canvas(&m_sky);
                paintZenith(canvas, c, r, night.moment, place);
            }
            p.drawPixmap(0, 0, m_sky);
        }
        auto tone = [](QColor color, qreal a) { color.setAlphaF(float(a)); return color; };
        // Bearing ring.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(tone(t.star, .35), 1));
        p.drawEllipse(c, r, r);
        for (int a = 0; a < 360; a += 5) {
            const QPointF d(std::sin(qDegreesToRadians(double(a))), -std::cos(qDegreesToRadians(double(a))));
            const bool main = a % 90 == 0;
            if (main) continue;
            p.setPen(QPen(tone(t.star, a % 15 ? .22 : .45), .8));
            p.drawLine(c + d * (r + 3), c + d * (r + (a % 15 ? 6 : 10)));
        }
        QFont font(sansFamily());
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(t.muted);
        const QStringList names{QStringLiteral("北"), QStringLiteral("西"), QStringLiteral("南"), QStringLiteral("东")};
        for (int i = 0; i < 4; ++i) {
            const QPointF d(std::sin(i * M_PI_2), -std::cos(i * M_PI_2));
            const QPointF at = c + d * (r + 11);
            p.drawText(QRectF(at.x() - 10, at.y() - 10, 20, 20), Qt::AlignCenter, names[i]);
        }
        // One moon for each of the last thirty nights; light grows with writing.
        for (int i = 0; i < m_days.size(); ++i) {
            const auto& day = m_days[i];
            const QPointF d = direction(i), at = c + d * (r + 31);
            if (day.count) {
                const qreal length = std::min(18., 4 + 5 * std::sqrt(double(day.count)));
                p.setPen(QPen(i == m_hover ? t.heading : t.star, 2, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(c + d * (r + 43), c + d * (r + 43 + length));
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(tone(t.muted, .6));
                p.drawEllipse(c + d * (r + 43), .9, .9);
            }
            p.setOpacity(day.count || i == 0 || i == m_hover ? 1 : .55);
            paintMoon(p, at, i == m_hover ? 7.5 : 6, day.elongation, place.latitude < 0);
            p.setOpacity(1);
            if (i == 0) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(t.accent, 1.5));
                p.drawEllipse(at, 9.6, 9.6);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        const int hit = dayAt(event->position());
        if (hit == m_hover) return;
        m_hover = hit;
        setCursor(hit >= 0 && m_days[hit].note ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
        if (hit < 0) { QToolTip::hideText(); return; }
        const auto& day = m_days[hit];
        QToolTip::showText(event->globalPosition().toPoint(), QStringLiteral("%1%2，%3\n%4")
            .arg(hit ? QString() : QStringLiteral("今天，"), dayText(day.date), Sky::phaseName(day.elongation),
                 day.count ? QStringLiteral("最后修改于这天的笔记有 %1 篇，点击打开最近一篇").arg(day.count) : QStringLiteral("这天没有留下笔记")), this);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        const int hit = dayAt(event->position());
        if (event->button() == Qt::LeftButton && hit >= 0 && m_days[hit].note && open) open(m_days[hit].note);
    }
    void leaveEvent(QEvent*) override { m_hover = -1; update(); }
private:
    QPointF centre() const { return QRectF(rect()).center(); }
    qreal radius() const { return std::max(80., std::min(width(), height()) / 2. - 66); }
    static QPointF direction(int day)
    {
        const double a = qDegreesToRadians(-360. * day / Nights);
        return {std::sin(a), -std::cos(a)};
    }
    int dayAt(QPointF point) const
    {
        const QPointF v = point - centre();
        const double distance = std::hypot(v.x(), v.y());
        if (distance < radius() + 19 || distance > radius() + 66) return -1;
        const double angle = std::fmod(720 - qRadiansToDegrees(std::atan2(v.x(), -v.y())), 360.);
        const int day = int(std::round(angle / (360. / Nights))) % Nights;
        return day < m_days.size() ? day : -1;
    }
    QVariantAnimation* m_turn;
    QList<Day> m_days;
    QPixmap m_sky;
    QSize m_skySize;
    QColor m_skyTone, m_skyInk;
    double m_sweep = 0;
    int m_hover = -1;
};

bool HomeView::opensAtLaunch() { return QSettings().value("home/openAtLaunch", false).toBool(); }

HomeView::HomeView(QWidget* parent) : QWidget(parent), m_clock(new QTimer(this))
{
    using namespace NocturneUi;
    setObjectName("homeView");
    setFocusPolicy(Qt::StrongFocus);
    auto label = [this](const char* name) {
        auto* text = new QLabel(this);
        text->setObjectName(name);
        text->setTextFormat(Qt::PlainText);
        return text;
    };
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(12, 8, 40, 14);
    row->setSpacing(28);
    auto* left = new QVBoxLayout;
    m_dial = new SkyDial(this);
    m_dial->open = [this](qint64 id) { emit openNote(id); };
    left->addWidget(m_dial, 1);
    auto* key = label("homeNote");
    key->setText(QStringLiteral("外圈是最近三十天的月亮，光芒越长，那天留下的笔记越多"));
    key->setAlignment(Qt::AlignCenter);
    key->setWordWrap(true);
    left->addWidget(key);
    row->addLayout(left, 12);

    auto* side = new QWidget(this);
    side->setMaximumWidth(480);
    side->setMinimumWidth(320);
    auto* column = new QVBoxLayout(side);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addStretch();
    m_date = label("homeDate");
    m_moon = label("homeSky");
    m_where = label("homeSky");
    m_where->setWordWrap(true);
    column->addWidget(m_date);
    column->addSpacing(6);
    column->addWidget(m_moon);
    column->addSpacing(2);
    column->addWidget(m_where);
    column->addSpacing(20);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(10);
    auto* create = new QPushButton(QStringLiteral("新建笔记"), side);
    create->setObjectName("homeCreate");
    create->setProperty("primaryAction", true);
    create->setProperty("iconTone", "primary");
    setGlyph(create, Glyph::Plus);
    auto* sticky = new QPushButton(QStringLiteral("桌面便签"), side);
    sticky->setObjectName("homeSticky");
    setGlyph(sticky, Glyph::Sticky);
    actions->addWidget(create);
    actions->addWidget(sticky);
    actions->addStretch();
    column->addLayout(actions);
    column->addSpacing(22);
    m_recentTitle = label("homeSection");
    m_recentTitle->setText(QStringLiteral("接着写"));
    column->addWidget(m_recentTitle);
    column->addSpacing(4);
    m_recent = new QVBoxLayout;
    m_recent->setSpacing(0);
    column->addLayout(m_recent);
    column->addSpacing(16);
    m_todoTitle = label("homeSection");
    column->addWidget(m_todoTitle);
    column->addSpacing(4);
    m_open = new QVBoxLayout;
    m_open->setSpacing(0);
    column->addLayout(m_open);
    column->addStretch();
    auto* foot = new QHBoxLayout;
    foot->setSpacing(4);
    m_place = label("homeNote");
    auto* change = new QPushButton(QStringLiteral("更改"), side);
    change->setObjectName("homeLink");
    change->setAccessibleName(QStringLiteral("更改观测纬度"));
    change->setCursor(Qt::PointingHandCursor);
    foot->addWidget(m_place);
    foot->addWidget(change);
    foot->addStretch();
    auto* launch = new QCheckBox(QStringLiteral("打开时先到这里"), side);
    launch->setObjectName("homeAtLaunch");
    launch->setChecked(opensAtLaunch());
    foot->addWidget(launch);
    column->addLayout(foot);
    row->addWidget(side, 9);

    connect(create, &QPushButton::clicked, this, &HomeView::createNote);
    connect(sticky, &QPushButton::clicked, this, &HomeView::createSticky);
    connect(change, &QPushButton::clicked, this, &HomeView::latitudeRequested);
    connect(launch, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("home/openAtLaunch", on); });
    m_clock->setInterval(60000);
    connect(m_clock, &QTimer::timeout, this, &HomeView::refreshSky);
}

void HomeView::setContent(const QList<NoteSummary>& notes, const QHash<qint64, QString>& folders, const QList<TodoRecord>& todos)
{
    m_notes = notes;
    std::stable_sort(m_notes.begin(), m_notes.end(), [](const auto& a, const auto& b) { return a.updatedAt > b.updatedAt; });
    m_folders = folders;
    m_todos.clear();
    for (const auto& todo : todos) if (!todo.done) m_todos.append(todo);
    m_dial->setNotes(m_notes);
    m_noteRows = m_todoRows = -1;
    rebuildRows();
}

void HomeView::rebuildRows()
{
    // Rows follow the window height; nothing scrolls on this page.
    int room = height() - 290;
    const int todos = m_todos.isEmpty() ? 0 : std::clamp((room - 180) / 34, 1, std::min(4, int(m_todos.size())));
    if (todos) room -= 46 + todos * 34;
    const int notes = std::clamp(room / 42, 1, 5);
    if (notes == m_noteRows && todos == m_todoRows) return;
    m_noteRows = notes;
    m_todoRows = todos;
    for (auto* layout : {m_recent, m_open})
        while (auto* item = layout->takeAt(0)) {
            if (item->widget()) { item->widget()->hide(); item->widget()->deleteLater(); }
            delete item;
        }
    auto* side = m_date->parentWidget();
    m_recentTitle->setVisible(!m_notes.isEmpty());
    for (int i = 0; i < std::min(notes, int(m_notes.size())); ++i) {
        const auto& note = m_notes[i];
        auto* row = new HomeRow(HomeRow::Note, note.title.trimmed().isEmpty() ? QStringLiteral("无标题笔记") : note.title,
            m_folders.value(note.folderId).section(" / ", -1), shortTime(note.updatedAt), side);
        row->setToolTip(note.excerpt.left(120));
        connect(row, &QPushButton::clicked, this, [this, id = note.id] { emit openNote(id); });
        m_recent->addWidget(row);
    }
    m_todoTitle->setVisible(todos > 0);
    m_todoTitle->setText(m_todos.size() > todos ? QStringLiteral("未完的事 · 还有 %1 件").arg(m_todos.size() - todos)
                                                : QStringLiteral("未完的事"));
    for (int i = 0; i < todos; ++i) {
        const auto& todo = m_todos[i];
        auto* row = new HomeRow(HomeRow::Todo, todo.text, todo.noteTitle, {}, side);
        row->setToolTip(QStringLiteral("点击完成；再点一次恢复"));
        connect(row, &QPushButton::toggled, this, [this, id = todo.id](bool done) { emit todoToggled(id, done); });
        m_open->addWidget(row);
    }
}

void HomeView::refreshSky()
{
    const auto place = Sky::observer();
    const auto now = QDateTime::currentDateTime();
    const auto night = Sky::night(now, place);
    const auto moon = Sky::moon(night.moment);
    const auto at = Sky::horizontal(moon.position, night.moment, place);
    m_date->setText(dayText(now.date()).section(' ', 0, 0));
    m_moon->setText(QStringLiteral("%1，%2，被照亮 %3%").arg(dayText(now.date()).section(' ', 1), Sky::phaseName(moon.elongation))
                        .arg(qRound(moon.illumination * 100)));
    QString where;
    const auto crossing = Sky::moonCrossing(night.moment, place, at.altitude <= 0);
    const auto clock = crossing.isValid() ? crossing.toLocalTime().toString("HH:mm") : QString();
    if (at.altitude > 0) {
        where = QStringLiteral("月亮%1在%2方 %3° 高处").arg(night.live ? QStringLiteral("此刻") : QStringLiteral("今晚九点"),
            Sky::directionName(at.azimuth)).arg(qRound(at.altitude));
        if (!clock.isEmpty()) where += QStringLiteral("，%1 落下").arg(clock);
    } else {
        where = clock.isEmpty() ? QStringLiteral("今夜看不到月亮") : QStringLiteral("月亮还在海面以下，%1 升起").arg(clock);
    }
    if (!night.live) where += QStringLiteral("。天还亮着，星图先画出今晚九点的样子");
    m_where->setText(where + QStringLiteral("。"));
    m_place->setText(QStringLiteral("按%1 %2° 计算").arg(place.latitude < 0 ? QStringLiteral("南纬") : QStringLiteral("北纬"))
                         .arg(qRound(std::abs(place.latitude))));
    m_place->setToolTip(QStringLiteral("经度取自系统时区。全部在本机计算，不定位，不联网。"));
    m_dial->refresh();
}

void HomeView::turnSky() { m_dial->turn(); }
void HomeView::resizeEvent(QResizeEvent* event) { QWidget::resizeEvent(event); rebuildRows(); }
void HomeView::showEvent(QShowEvent* event) { QWidget::showEvent(event); refreshSky(); m_clock->start(); }
void HomeView::hideEvent(QHideEvent* event) { QWidget::hideEvent(event); m_clock->stop(); m_dial->stop(); }

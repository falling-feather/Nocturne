#include "QuickPanel.h"
#include "Appearance.h"
#include "Sky.h"
#include "SkyPaint.h"
#include "WindowChrome.h"
#include <QAbstractButton>
#include <QAction>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <cmath>
#include <functional>

using namespace NocturneUi;

namespace {
constexpr int PanelWidth = 352, SkyHeight = 178, Horizon = 154;

QColor faint(QColor color, int opacity) { color.setAlpha(qBound(0, opacity, 255)); return color; }

QFont ui(int pixels, bool medium = false)
{
    QFont font(sansFamily());
    font.setPixelSize(pixels);
    if (medium) font.setWeight(QFont::Medium);
    return font;
}

class Moon final : public QAbstractButton
{
public:
    Moon(QWidget* parent, QAction* action, const Theme& palette) : QAbstractButton(parent), m_palette(palette)
    {
        setObjectName("quickPalette_" + palette.id);
        setAccessibleName(QStringLiteral("配色：") + palette.name);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setFixedSize(46, 46);
        setText(palette.name);
        connect(this, &QAbstractButton::clicked, action, [action] { action->trigger(); });
    }
    std::function<void(const QString&)> named;
protected:
    void enterEvent(QEnterEvent* event) override { QAbstractButton::enterEvent(event); if (named) named(text()); }
    void leaveEvent(QEvent* event) override { QAbstractButton::leaveEvent(event); if (named) named({}); }
    void focusInEvent(QFocusEvent* event) override
    {
        QAbstractButton::focusInEvent(event);
        if (named && event->reason() != Qt::PopupFocusReason) named(text());
    }
    void focusOutEvent(QFocusEvent* event) override { QAbstractButton::focusOutEvent(event); if (named) named({}); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const bool current = t.id == m_palette.id;
        const QPointF c(width() / 2., height() / 2.);
        const qreal r = current ? 13.5 : underMouse() || hasFocus() ? 11.5 : 9.5;
        if (current) {
            QRadialGradient light(c, 23);
            light.setColorAt(0, faint(t.star, 120));
            light.setColorAt(.6, faint(t.star, 38));
            light.setColorAt(1, faint(t.star, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(light);
            p.drawEllipse(c, 23, 23);
        }
        // Night side in the palette's hull colour, day side in its bright one.
        p.setPen(QPen(faint(t.star, 90), .8));
        p.setBrush(sceneColor(m_palette.rail));
        p.drawEllipse(c, r, r);
        QPainterPath disc, shade;
        disc.addEllipse(c, r, r);
        shade.addEllipse(c + QPointF(-r * .62, -r * .16), r * 1.02, r * 1.02);
        p.setPen(Qt::NoPen);
        p.setBrush(sceneColor(m_palette.primary));
        p.drawPath(disc - shade);
        p.setBrush(sceneColor(m_palette.accent));
        p.drawEllipse(c + QPointF(-r * .3, r * .12), r * .19, r * .19);
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(t.accent, 1.2));
            p.drawEllipse(c, r + 4, r + 4);
        }
    }
private:
    Theme m_palette;
};

class LayoutTile final : public QAbstractButton
{
public:
    LayoutTile(QWidget* parent, QAction* action) : QAbstractButton(parent), m_id(action->data().toString())
    {
        setObjectName("quickLayout_" + m_id);
        setText(action->text());
        setAccessibleName(QStringLiteral("布局：") + action->text());
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setFixedHeight(88);
        connect(this, &QAbstractButton::clicked, action, [action] { action->trigger(); });
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const bool current = profile().id == m_id;
        const QRect picture(4, 4, width() - 8, 56);
        if (current || underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(current ? t.selected : t.hover);
            p.drawRoundedRect(rect(), 10, 10);
        }
        paintLayout(p, picture, current ? profile() : readLayout(m_id));
        p.setFont(ui(13, current));
        p.setPen(current ? t.heading : t.muted);
        p.drawText(QRect(0, 62, width(), 24), Qt::AlignCenter, text());
        if (current) {
            const int half = p.fontMetrics().horizontalAdvance(text()) / 2;
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawEllipse(QPointF(width() / 2. - half - 9, 74), 2.4, 2.4);
        }
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(t.accent, 1.2));
            p.drawRoundedRect(QRectF(rect()).adjusted(.6, .6, -.6, -.6), 10, 10);
        }
    }
private:
    QString m_id;
};

class SettingRow final : public QAbstractButton
{
public:
    SettingRow(QWidget* parent, const QuickRow& row) : QAbstractButton(parent), m_glyph(row.glyph), m_state(row.state)
    {
        setText(QString(row.action->text()).remove(QStringLiteral("…")));
        setAccessibleName(text());
        setAccessibleDescription(m_state);
        setObjectName("quickRow_" + (row.action->objectName().isEmpty() ? text() : row.action->objectName()));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setFixedHeight(38);
        setToolTip(m_state);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto& t = theme();
        const bool lit = underMouse() || hasFocus();
        if (lit) {
            // Lamplight reaches in from the helm's side.
            QLinearGradient light(0, 0, width(), 0);
            light.setColorAt(0, t.selection);
            light.setColorAt(1, faint(t.selection, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(light);
            p.drawRoundedRect(rect(), 9, 9);
        }
        NocturneUi::icon(m_glyph, lit ? t.heading : t.muted).paint(&p, QRect(12, 10, 18, 18));
        p.setFont(ui(14));
        p.setPen(lit ? t.heading : t.text);
        const int name = p.fontMetrics().horizontalAdvance(text());
        p.drawText(QRect(42, 0, name + 4, height()), Qt::AlignVCenter, text());
        p.setFont(ui(12));
        p.setPen(lit ? t.text : t.muted);
        const QRect rest(42 + name + 16, 0, width() - name - 70, height());
        p.drawText(rest, Qt::AlignVCenter | Qt::AlignRight,
                   p.fontMetrics().elidedText(m_state, Qt::ElideMiddle, qMax(0, rest.width())));
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(t.accent, 1));
            p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 9, 9);
        }
    }
private:
    Glyph m_glyph;
    QString m_state;
};
}

QuickPanel::QuickPanel(QWidget* parent) : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    setObjectName("quickPanel");
    setAccessibleName(QStringLiteral("快捷设置"));
    // A second click on the helm closes the panel instead of reopening it.
    setAttribute(Qt::WA_NoMouseReplay);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFixedWidth(PanelWidth);
    m_body = new QVBoxLayout(this);
    m_body->setContentsMargins(12, SkyHeight + 4, 12, 10);
    m_body->setSpacing(1);
    m_rise = new QTimer(this);
    m_rise->setInterval(16);
    connect(m_rise, &QTimer::timeout, this, [this] {
        const qreal t = qMin(1., m_clock.elapsed() / 460.);
        m_risen = 1 - std::pow(1 - t, 3);
        if (t >= 1) m_rise->stop();
        place();
        update(0, 0, width(), SkyHeight);
    });
}

void QuickPanel::setContent(const QString& headline, const QString& detail, const QList<QAction*>& palettes,
                            const QList<QAction*>& layouts, const QList<QuickRow>& rows, const QList<QAction*>& links)
{
    m_headline = headline;
    m_detail = detail;
    m_hoverName.clear();
    qDeleteAll(m_moons);
    m_moons.clear();
    while (auto* item = m_body->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const auto themes = availableThemes();
    constexpr int MostMoons = 9; // more than that and the arc stops being readable
    for (const auto& palette : themes) {
        QAction* action = nullptr;
        for (auto* candidate : palettes) if (candidate->data().toString() == palette.id) action = candidate;
        if (!action || (m_moons.size() >= MostMoons && palette.id != theme().id)) continue;
        if (m_moons.size() >= MostMoons) delete m_moons.takeLast();
        auto* moon = new Moon(this, action, palette);
        moon->named = [this](const QString& name) { m_hoverName = name; update(0, 0, width(), SkyHeight); };
        m_moons.append(moon);
    }
    auto* tiles = new QWidget(this);
    auto* tileRow = new QHBoxLayout(tiles);
    tileRow->setContentsMargins(0, 0, 0, 6);
    tileRow->setSpacing(6);
    for (auto* action : layouts) tileRow->addWidget(new LayoutTile(tiles, action), 1);
    m_body->addWidget(tiles);
    for (const auto& row : rows) {
        auto* line = new QWidget(this);
        auto* lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->setSpacing(2);
        auto* button = new SettingRow(line, row);
        lineLayout->addWidget(button, 1);
        connect(button, &QAbstractButton::clicked, this, [this, action = row.action] { leaveFor(action); });
        if (row.side) {
            auto* side = new QToolButton(line);
            side->setObjectName("quickSide");
            side->setToolTip(row.side->text());
            side->setAccessibleName(row.side->text());
            side->setFixedSize(34, 34);
            setGlyph(side, row.sideGlyph);
            lineLayout->addWidget(side);
            connect(side, &QToolButton::clicked, this, [this, action = row.side] { leaveFor(action); });
        }
        m_body->addWidget(line);
    }
    auto* footer = new QWidget(this);
    auto* footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(2, 8, 2, 0);
    footerRow->setSpacing(4);
    for (auto* action : links) {
        auto* link = new QToolButton(footer);
        link->setObjectName("quickLink");
        link->setText(QString(action->text()).section(QStringLiteral(" · "), 0, 0).remove(QStringLiteral("…"))
                      + "  " + action->shortcut().toString(QKeySequence::NativeText));
        footerRow->addWidget(link);
        connect(link, &QToolButton::clicked, this, [this, action] { leaveFor(action); });
        if (action == links.first()) footerRow->addStretch();
    }
    m_body->addWidget(footer);
    setFixedHeight(m_body->sizeHint().height());
    place();
}

void QuickPanel::leaveFor(QAction* action)
{
    close();
    // Dialogs open after the popup has given the mouse back.
    QTimer::singleShot(0, action, [action] { action->trigger(); });
}

void QuickPanel::place()
{
    // Moons climb from the left horizon, culminate and descend, like the real one.
    const int count = int(m_moons.size());
    for (int i = 0; i < count; ++i) {
        const qreal f = count == 1 ? .5 : (i + .5) / count;
        const qreal angle = M_PI * (1 - (.09 + .82 * f) * m_risen);
        const QPointF at(width() / 2. + 150 * std::cos(angle), Horizon - 8 - 104 * std::sin(angle));
        m_moons[i]->move((at - QPointF(m_moons[i]->width(), m_moons[i]->height()) / 2).toPoint());
        m_moons[i]->show();
    }
}

void QuickPanel::openBeside(QWidget* button)
{
    const auto corner = button->mapToGlobal(QPoint(button->width() + 10, button->height() + 4));
    const auto screen = button->screen()->availableGeometry();
    move(qBound(screen.left() + 6, corner.x(), qMax(screen.left() + 6, screen.right() - width() - 6)),
         qBound(screen.top() + 6, corner.y() - height(), qMax(screen.top() + 6, screen.bottom() - height() - 6)));
    show();
    setFocus(Qt::PopupFocusReason);
}

void QuickPanel::showEvent(QShowEvent* event)
{
    QFrame::showEvent(event);
    WindowChrome::roundCorners(this);
    m_risen = 1;
    if (!QSettings().value("appearance/starMapReducedMotion", false).toBool()) {
        m_risen = 0;
        m_clock.start();
        m_rise->start();
    }
    place();
}

void QuickPanel::hideEvent(QHideEvent* event)
{
    m_rise->stop();
    QFrame::hideEvent(event);
}

void QuickPanel::changeEvent(QEvent* event)
{
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange && isVisible()) {
        WindowChrome::roundCorners(this);
        refreshIcons(this);
    }
}

void QuickPanel::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Right) { focusNextChild(); return; }
    if (event->key() == Qt::Key_Up || event->key() == Qt::Key_Left) { focusPreviousChild(); return; }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && focusWidget() != this)
        if (auto* button = qobject_cast<QAbstractButton*>(focusWidget())) { button->click(); return; }
    QFrame::keyPressEvent(event);
}

void QuickPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto& t = theme();
    const bool ink = t.paper.lightness() > 128;
    p.fillRect(rect(), t.panel);
    QLinearGradient sky(0, 0, 0, Horizon);
    sky.setColorAt(0, t.titleBar);
    sky.setColorAt(1, ink ? faint(t.glow, 150) : t.glow);
    p.fillRect(QRect(0, 0, width(), Horizon), t.panel);
    p.fillRect(QRect(0, 0, width(), Horizon), sky);
    p.save();
    p.setClipRect(QRect(0, 0, width(), Horizon));
    const QPointF centre(width() / 2., Horizon - 8);
    // Star trails share the moons' path, each cut at its own length.
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 17; ++i) {
        const quint32 seed = quint32(i + 3) * 2654435761u;
        const qreal rx = 168 + i * 9, ry = 118 + i * 8;
        const qreal from = 8 + seed % 128, sweep = (16 + (seed >> 9) % 34) * m_risen;
        p.setPen(QPen(faint(t.star, 26 + (seed >> 4) % 46), i % 5 ? .7 : 1.1, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(centre.x() - rx, centre.y() - ry, rx * 2, ry * 2), int((180 - from) * 16), int(-sweep * 16));
    }
    p.setPen(QPen(faint(t.star, 34), .8, Qt::DotLine));
    p.drawArc(QRectF(centre.x() - 150, centre.y() - 104, 300, 208), 0, 180 * 16);
    p.restore();
    QFont title(serifFamily());
    title.setPixelSize(18);
    title.setWeight(QFont::DemiBold);
    p.setFont(title);
    p.setPen(t.heading);
    const bool naming = !m_hoverName.isEmpty();
    p.drawText(QRect(64, 82, width() - 128, 28), Qt::AlignCenter,
               p.fontMetrics().elidedText(naming ? m_hoverName.section(" · ", 0, 0) : m_headline, Qt::ElideRight, width() - 128));
    p.setFont(ui(12));
    p.setPen(ink ? t.text : t.muted.lighter(115));
    p.drawText(QRect(64, 110, width() - 128, 20), Qt::AlignCenter,
               naming ? m_hoverName.section(" · ", 1) : m_detail);
    // Sea level, with a broken reflection under the lit palette.
    QLinearGradient line(0, 0, width(), 0);
    line.setColorAt(0, faint(t.star, 20));
    line.setColorAt(.5, faint(t.star, 150));
    line.setColorAt(1, faint(t.star, 20));
    p.fillRect(QRectF(0, Horizon, width(), 1), line);
    for (auto* moon : m_moons) {
        if (moon->objectName() != "quickPalette_" + t.id) continue;
        const qreal x = moon->geometry().center().x();
        for (int i = 0; i < 5; ++i) {
            const qreal half = 13 - i * 2 + (i % 2) * 4;
            p.setPen(QPen(faint(t.accent, 150 - i * 28), 1.2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(x - half, Horizon + 4 + i * 4), QPointF(x + half, Horizon + 4 + i * 4));
        }
    }
}

#include "StarMapView.h"
#include "NocturneStyle.h"
#include <QApplication>
#include <QBitArray>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVector3D>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>

QColor workStageColor(WorkStage stage)
{
    QColor color("#8A9FB4");
    switch (stage)
    {
    case WorkStage::Idea:
        color = QColor("#E8C787");
        break;
    case WorkStage::InProgress:
        color = QColor("#70CEEE");
        break;
    case WorkStage::Completed:
        color = QColor("#8AD4AF");
        break;
    case WorkStage::Paused:
        color = QColor("#B09DCB");
        break;
    default:
        break;
    }
    // The same hues must stay legible as ink on the light sheet.
    if (NocturneUi::theme().paper.lightness() > 128)
        return QColor::fromHsv(color.hsvHue(), std::min(255, color.hsvSaturation() + 90), 145);
    return NocturneUi::sceneColor(color);
}

namespace
{
constexpr int NodeLimit = 800, EdgeLimit = 4000;
constexpr float GoldenAngle = 2.39996323f;
struct Star
{
    ItemKey key;
    QString title;
    EffectiveMetadata metadata;
    QVector3D position;
    QList<int> children, adjacent;
    int parent = 0;
    float extent = 20;
};
struct Link
{
    int a, b;
    bool manual;
};
struct Projection
{
    QPointF point;
    float depth = 0, scale = 1, radius = 0;
    bool visible = false;
};
QColor alpha(QColor color, int opacity)
{
    color.setAlpha(qBound(0, opacity, 255));
    return color;
}
float smooth(float t)
{
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
} // namespace

// The scene uses real XYZ coordinates and perspective projection. Billboards and
// paths are painted in depth order, keeping the existing Widgets-only runtime.
class StarMapCanvas final : public QWidget
{
  public:
    explicit StarMapCanvas(QWidget *parent) : QWidget(parent)
    {
        setObjectName("starMapCanvas");
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_OpaquePaintEvent);
        m_clock.start();
        m_animation = new QTimer(this);
        m_animation->setObjectName("starMapAnimationTimer");
        m_animation->setInterval(33);
        connect(m_animation, &QTimer::timeout, this, [this] { tick(); });
    }
    std::function<void(ItemKey)> open, attributes, relations;
    bool loaded() const
    {
        return !m_stars.isEmpty();
    }
    int nodeCount() const
    {
        return qMax(0, int(m_stars.size()) - 1);
    }
    int manualEdgeCount() const
    {
        return m_manualEdges;
    }
    bool edgesLimited() const
    {
        return m_edgesLimited;
    }
    QPoint position(ItemKey key) const
    {
        const auto it = m_index.constFind(key);
        return it == m_index.cend() ? QPoint(-10000, -10000) : m_projected[it.value()].point.toPoint();
    }
    void release()
    {
        stopMotion();
        m_stars = {};
        m_links = {};
        m_index = {};
        m_projected = {};
        m_order = {};
        m_highlight = {};
        m_hover = m_selected = m_dragNode = -1;
        m_manualEdges = 0;
        m_edgesLimited = false;
        m_pressed = false;
        unsetCursor();
        update();
    }
    void setMotionEnabled(bool enabled)
    {
        m_motion = enabled;
        if (!enabled)
        {
            if (m_flight >= 0)
            {
                m_target = m_toTarget;
                m_distance = m_toDistance;
            }
            stopMotion();
            project();
            update();
        }
    }
    void setCatalog(const QList<FolderRecord> &folders, const QList<NoteSummary> &notes,
                    const QList<ItemRelation> &relations, bool showNotes)
    {
        release();
        MetadataResolver resolver(folders);
        m_stars.append({{ItemKind::Folder, 0}, QStringLiteral("夜航 · 星图"), {}, {}});
        m_index.insert({ItemKind::Folder, 0}, 0);
        QList<ItemKey> parents{{ItemKind::Folder, 0}};
        auto add = [&](ItemKey key, ItemKey parent, const QString &title, EffectiveMetadata metadata) {
            if (nodeCount() >= NodeLimit || key.id <= 0 || m_index.contains(key))
                return;
            m_index.insert(key, m_stars.size());
            m_stars.append({key, title, metadata, {}});
            parents.append(parent);
        };
        for (const auto &folder : folders)
            add({ItemKind::Folder, folder.id}, {ItemKind::Folder, folder.parentId}, folder.name,
                resolver.folder(folder.id));
        if (showNotes)
            for (const auto &note : notes)
                add({ItemKind::Note, note.id}, {ItemKind::Folder, note.folderId}, note.title,
                    resolver.resolve(note.metadata, note.folderId));
        for (int i = 1; i < m_stars.size(); ++i)
        {
            int parent = m_index.value(parents[i], 0);
            QSet<int> seen{i};
            for (int walk = parent; walk; walk = m_index.value(parents[walk], 0))
            {
                if (seen.contains(walk))
                {
                    parent = 0;
                    break;
                }
                seen.insert(walk);
            }
            m_stars[i].parent = parent;
            m_stars[parent].children.append(i);
        }
        for (auto &star : m_stars)
            std::sort(star.children.begin(), star.children.end(), [&](int a, int b) {
                const int order = QString::compare(m_stars[a].title, m_stars[b].title, Qt::CaseInsensitive);
                return order ? order < 0 : m_stars[a].key < m_stars[b].key;
            });
        std::function<float(int)> measure = [&](int i) {
            auto &star = m_stars[i];
            if (star.children.isEmpty())
                return star.extent = star.key.kind == ItemKind::Folder ? 32.f : 18.f;
            float area = 0, maximum = 0;
            for (const int child : star.children)
            {
                const float r = measure(child);
                area += r * r;
                maximum = std::max(maximum, r);
            }
            return star.extent = star.children.size() == 1
                                     ? maximum + 42.f
                                     : std::max(62.f, std::sqrt(area) * .95f + maximum * .5f) + maximum;
        };
        measure(0);
        std::function<void(int)> place = [&](int i) {
            const auto children = m_stars[i].children;
            float maximum = 0;
            for (const int child : children)
                maximum = std::max(maximum, m_stars[child].extent);
            const float shell = children.size() == 1 ? 48.f : m_stars[i].extent - maximum;
            const float phase = float(quint64(m_stars[i].key.id) * 37 % 360) * .017453293f;
            for (int k = 0; k < children.size(); ++k)
            {
                const float vertical = 1.f - 2.f * (k + .5f) / children.size();
                const float radial = std::sqrt(std::max(0.f, 1 - vertical * vertical));
                const float angle = GoldenAngle * k + phase;
                const QVector3D direction(std::cos(angle) * radial, vertical * .82f,
                                          std::sin(angle) * radial);
                m_stars[children[k]].position = m_stars[i].position + direction * shell;
                place(children[k]);
            }
        };
        place(0);
        auto edge = [&](int a, int b, bool manual) {
            if (a == b)
                return;
            if (m_links.size() >= EdgeLimit)
            {
                m_edgesLimited = true;
                return;
            }
            m_links.append({a, b, manual});
            m_stars[a].adjacent.append(b);
            m_stars[b].adjacent.append(a);
            if (manual)
                ++m_manualEdges;
        };
        for (int i = 1; i < m_stars.size(); ++i)
            edge(m_stars[i].parent, i, false);
        for (const auto &relation : relations)
        {
            const auto a = m_index.constFind(relation.from), b = m_index.constFind(relation.to);
            if (a != m_index.cend() && b != m_index.cend())
                edge(a.value(), b.value(), true);
        }
        m_projected.resize(m_stars.size());
        m_highlight.resize(m_stars.size());
        m_order.resize(m_stars.size());
        std::iota(m_order.begin(), m_order.end(), 0);
        fit();
        if (m_motion)
        {
            m_reveal = m_clock.elapsed();
            startMotion();
        }
    }
    void fit()
    {
        if (!loaded())
            return;
        stopMotion();
        m_hover = m_selected = -1;
        m_highlight.fill(false);
        QVector3D lower = m_stars[0].position, upper = lower;
        for (const auto &star : m_stars)
            for (int axis = 0; axis < 3; ++axis)
            {
                lower[axis] = std::min(lower[axis], star.position[axis]);
                upper[axis] = std::max(upper[axis], star.position[axis]);
            }
        m_target = (lower + upper) * .5f;
        float radius = 55;
        for (const auto &star : m_stars)
            radius = std::max(radius, (star.position - m_target).length() + 28);
        m_yaw = -.32f;
        m_pitch = .24f;
        const float focal = height() * 1.05f;
        const float roomX = std::max(40.f, width() * .44f - 35);
        const float roomY = std::max(40.f, height() * .44f - 35);
        m_fitDistance = radius * 1.15f;
        for (const auto &star : m_stars)
        {
            const auto rotated = rotate(star.position - m_target);
            m_fitDistance =
                std::max(m_fitDistance, rotated.z() + std::max(std::abs(rotated.x()) * focal / roomX,
                                                               std::abs(rotated.y()) * focal / roomY));
        }
        m_fitDistance = std::max(140.f, m_fitDistance * 1.06f);
        m_distance = m_fitDistance;
        m_pan = {};
        m_fitted = true;
        project();
        update();
    }

  protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (m_fitted)
            fit();
        else
            project();
    }
    void hideEvent(QHideEvent *event) override
    {
        release();
        QWidget::hideEvent(event);
    }
    void wheelEvent(QWheelEvent *event) override
    {
        cancelFlight();
        const float factor = std::pow(1.0012f, event->angleDelta().y());
        m_distance = std::clamp(m_distance / factor, m_fitDistance * .12f, m_fitDistance * 6.f);
        m_fitted = false;
        project();
        update();
        event->accept();
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton)
            return;
        setFocus(Qt::MouseFocusReason);
        cancelFlight();
        m_press = m_last = event->position();
        m_dragNode = event->button() == Qt::LeftButton ? hit(event->position()) : -1;
        m_dragged = false;
        m_panning = event->button() == Qt::MiddleButton || event->modifiers().testFlag(Qt::ShiftModifier) ||
                    event->modifiers().testFlag(Qt::ControlModifier);
        m_pressed = true;
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const auto point = event->position();
        if (!m_pressed)
        {
            setHover(hit(point));
            return;
        }
        if (!m_dragged && QLineF(point, m_press).length() < QApplication::startDragDistance())
            return;
        m_dragged = true;
        m_fitted = false;
        const auto delta = point - m_last;
        m_last = point;
        if (m_panning)
        {
            m_pan += delta;
            setCursor(Qt::ClosedHandCursor);
        }
        else if (m_dragNode >= 0)
        {
            const auto scale = std::max(.001f, m_projected[m_dragNode].scale);
            m_stars[m_dragNode].position += unrotate(QVector3D(delta.x() / scale, -delta.y() / scale, 0));
            m_selected = m_dragNode;
            highlight();
            setCursor(Qt::ClosedHandCursor);
        }
        else
        {
            m_yaw += delta.x() * .008f;
            m_pitch = std::clamp(m_pitch + float(delta.y()) * .008f, -1.35f, 1.35f);
            setCursor(Qt::SizeAllCursor);
        }
        project();
        update();
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_pressed)
            return;
        if (!m_dragged && event->button() == Qt::LeftButton)
        {
            const int node = hit(event->position());
            if (node >= 0)
                focusStar(node);
            else
            {
                m_selected = -1;
                highlight();
                update();
            }
        }
        m_pressed = false;
        m_dragNode = -1;
        unsetCursor();
        event->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        m_pressed = false;
        const int node = hit(event->position());
        if (node > 0 && open)
            open(m_stars[node].key);
        event->accept();
    }
    void leaveEvent(QEvent *event) override
    {
        setHover(-1);
        QToolTip::hideText();
        QWidget::leaveEvent(event);
    }
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip)
        {
            if (m_hover >= 0)
            {
                const auto &star = m_stars[m_hover];
                QToolTip::showText(mapToGlobal(m_projected[m_hover].point.toPoint()),
                                   star.title.toHtmlEscaped() + "<br>" + stageLabel(star.metadata.stage) +
                                       " · " + purposeLabel(star.metadata.purpose),
                                   this);
            }
            return true;
        }
        return QWidget::event(event);
    }
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const int node = hit(event->pos());
        if (node <= 0)
            return;
        const auto key = m_stars[node].key;
        QMenu menu(this);
        menu.addAction(QStringLiteral("聚焦"), [this, key] {
            const auto current = m_index.constFind(key);
            if (current != m_index.cend())
                focusStar(current.value());
        });
        menu.addAction(QStringLiteral("打开"), [this, key] {
            if (open)
                open(key);
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("属性与分类…"), [this, key] {
            if (attributes)
                attributes(key);
        });
        menu.addAction(QStringLiteral("关联资料…"), [this, key] {
            if (relations)
                relations(key);
        });
        menu.exec(event->globalPos());
        event->accept();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Home)
            fit();
        else if (event->key() == Qt::Key_Escape)
        {
            cancelFlight();
            m_selected = m_hover = -1;
            highlight();
            update();
        }
        else if (event->key() >= Qt::Key_Left && event->key() <= Qt::Key_Down)
        {
            cancelFlight();
            if (event->key() == Qt::Key_Left)
                m_yaw -= .12f;
            if (event->key() == Qt::Key_Right)
                m_yaw += .12f;
            if (event->key() == Qt::Key_Up)
                m_pitch -= .10f;
            if (event->key() == Qt::Key_Down)
                m_pitch += .10f;
            m_pitch = std::clamp(m_pitch, -1.35f, 1.35f);
            m_fitted = false;
            project();
            update();
        }
        else
            QWidget::keyPressEvent(event);
    }
    void paintEvent(QPaintEvent *) override;

  private:
    QVector3D rotate(const QVector3D &p) const
    {
        const float x = std::cos(m_yaw) * p.x() + std::sin(m_yaw) * p.z();
        const float z = -std::sin(m_yaw) * p.x() + std::cos(m_yaw) * p.z();
        return {x, std::cos(m_pitch) * p.y() - std::sin(m_pitch) * z,
                std::sin(m_pitch) * p.y() + std::cos(m_pitch) * z};
    }
    QVector3D unrotate(const QVector3D &p) const
    {
        const float y = std::cos(m_pitch) * p.y() + std::sin(m_pitch) * p.z();
        const float z = -std::sin(m_pitch) * p.y() + std::cos(m_pitch) * p.z();
        return {std::cos(m_yaw) * p.x() - std::sin(m_yaw) * z, y,
                std::sin(m_yaw) * p.x() + std::cos(m_yaw) * z};
    }
    void project()
    {
        if (!loaded())
            return;
        const float focal = height() * 1.05f;
        const QPointF center(width() * .5, height() * .5);
        for (int i = 0; i < m_stars.size(); ++i)
        {
            const auto rotated = rotate(m_stars[i].position - m_target);
            const float distance = m_distance - rotated.z();
            auto &p = m_projected[i];
            p.visible = distance > std::max(5.f, m_distance * .025f);
            p.depth = distance;
            if (!p.visible)
                continue;
            p.scale = focal / distance;
            p.point = center + m_pan + QPointF(rotated.x(), -rotated.y()) * p.scale;
            const float base = i == 0 ? 10.f : m_stars[i].key.kind == ItemKind::Folder ? 6.3f : 2.8f;
            p.radius = base * std::clamp(p.scale * m_fitDistance / std::max(1.f, focal), .45f, 2.f);
            p.visible = rect().adjusted(-45, -45, 45, 45).contains(p.point.toPoint());
        }
        std::sort(m_order.begin(), m_order.end(),
                  [&](int a, int b) { return m_projected[a].depth > m_projected[b].depth; });
    }
    int hit(QPointF point) const
    {
        for (auto it = m_order.crbegin(); it != m_order.crend(); ++it)
        {
            const auto &p = m_projected[*it];
            if (p.visible && QLineF(p.point, point).length() < std::max(10.f, p.radius + 5))
                return *it;
        }
        return -1;
    }
    void highlight()
    {
        m_highlight.fill(false);
        const int active = m_hover >= 0 ? m_hover : m_selected;
        if (active < 0)
            return;
        m_highlight.setBit(active);
        for (const int neighbor : m_stars[active].adjacent)
            m_highlight.setBit(neighbor);
    }
    void setHover(int node)
    {
        if (m_hover == node)
            return;
        m_hover = node;
        highlight();
        if (node >= 0)
        {
            setCursor(Qt::PointingHandCursor);
            if (m_motion)
            {
                m_pulse = m_clock.elapsed();
                startMotion();
            }
        }
        else
            unsetCursor();
        update();
    }
    void focusStar(int node)
    {
        if (node < 0 || node >= m_stars.size())
            return;
        m_selected = node;
        m_hover = -1;
        m_pan = {};
        highlight();
        m_fitted = false;
        m_fromTarget = m_target;
        m_toTarget = m_stars[node].position;
        m_fromDistance = m_distance;
        m_toDistance = std::min(m_distance, m_fitDistance * .58f);
        if (m_motion)
        {
            m_flight = m_pulse = m_clock.elapsed();
            startMotion();
        }
        else
        {
            m_target = m_toTarget;
            m_distance = m_toDistance;
            project();
            update();
        }
    }
    void cancelFlight()
    {
        m_flight = -1;
    }
    void stopMotion()
    {
        m_animation->stop();
        m_flight = m_pulse = m_reveal = -1;
    }
    void startMotion()
    {
        if (isVisible() && loaded() && !window()->isMinimized() && !m_animation->isActive())
            m_animation->start();
    }
    void tick()
    {
        if (!isVisible() || window()->isMinimized() || !loaded())
        {
            stopMotion();
            return;
        }
        const auto now = m_clock.elapsed();
        if (m_flight >= 0)
        {
            const float t = float(now - m_flight) / 420.f;
            const float eased = smooth(t);
            m_target = m_fromTarget * (1 - eased) + m_toTarget * eased;
            m_distance = m_fromDistance * (1 - eased) + m_toDistance * eased;
            project();
            if (t >= 1)
                m_flight = -1;
        }
        if (m_pulse >= 0 && now - m_pulse >= 720)
            m_pulse = -1;
        if (m_reveal >= 0 && now - m_reveal >= 450)
            m_reveal = -1;
        update();
        if (m_flight < 0 && m_pulse < 0 && m_reveal < 0)
            m_animation->stop();
    }
    QPainterPath linkPath(const Link &link) const
    {
        const auto a = m_projected[link.a].point, b = m_projected[link.b].point;
        const auto delta = b - a;
        const float length = std::max(1., std::hypot(delta.x(), delta.y()));
        const QPointF normal(-delta.y() / length, delta.x() / length);
        const auto bend = normal * std::min(link.manual ? 38. : 15., length * .16);
        QPainterPath path(a);
        path.cubicTo(a + delta * .32 + bend, a + delta * .70 + bend, b);
        return path;
    }
    QList<Star> m_stars;
    QList<Link> m_links;
    QHash<ItemKey, int> m_index;
    QList<Projection> m_projected;
    QList<int> m_order;
    QBitArray m_highlight;
    QTimer *m_animation = nullptr;
    QElapsedTimer m_clock;
    QVector3D m_target, m_fromTarget, m_toTarget;
    float m_distance = 500, m_fitDistance = 500, m_fromDistance = 500, m_toDistance = 500;
    float m_yaw = -.32f, m_pitch = .24f;
    QPointF m_pan, m_press, m_last;
    qint64 m_flight = -1, m_pulse = -1, m_reveal = -1;
    int m_hover = -1, m_selected = -1, m_dragNode = -1, m_manualEdges = 0;
    bool m_motion = true, m_pressed = false, m_dragged = false, m_panning = false;
    bool m_fitted = true, m_edgesLimited = false;
};

void StarMapCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto &t = NocturneUi::theme();
    const bool ink = t.paper.lightness() > 128;
    QPainterPath sheet;
    sheet.addRoundedRect(rect(), NocturneUi::SheetRadius, NocturneUi::SheetRadius);
    p.fillPath(sheet, t.paper);
    QRadialGradient sky(width() * .53, height() * .46, std::max(width(), height()) * .62);
    sky.setColorAt(0, alpha(t.glow, ink ? 60 : 120));
    sky.setColorAt(.55, alpha(t.glow, ink ? 25 : 45));
    sky.setColorAt(1, alpha(t.glow, 0));
    p.fillPath(sheet, sky);
    p.setPen(Qt::NoPen);
    for (quint32 i = 0; i < 240; ++i)
    {
        const quint32 seed = (i + 1) * 2654435761u;
        const float x = (seed % 10007) / 10007.f;
        const float y = ((seed >> 8) % 9973) / 9973.f;
        p.setBrush(alpha(t.star, 25 + seed % 65));
        const float r = seed % 23 == 0 ? 1.2f : .55f;
        p.drawEllipse(QPointF(x * width(), y * height()), r, r);
    }
    if (!loaded())
        return;
    const float reveal = m_reveal >= 0 ? smooth(float(m_clock.elapsed() - m_reveal) / 450) : 1;
    p.setOpacity(.25 + .75 * reveal);
    const int active = m_hover >= 0 ? m_hover : m_selected;
    // A bounded number of soft clouds gives the clusters volume without a full-frame bloom pass.
    int clouds = 0;
    for (const int i : m_order)
    {
        const auto &star = m_stars[i];
        const auto &point = m_projected[i];
        if (!point.visible || star.children.isEmpty() || ++clouds > 64)
            continue;
        const float radius = std::clamp(34.f + std::sqrt(float(star.children.size())) * 12, 40.f, 110.f);
        const auto color = workStageColor(star.metadata.stage);
        QRadialGradient cloud(point.point, radius);
        cloud.setColorAt(0, alpha(color, active < 0 || m_highlight[i] ? 20 : 5));
        cloud.setColorAt(.4, alpha(color, 5));
        cloud.setColorAt(1, Qt::transparent);
        p.setBrush(cloud);
        p.drawEllipse(point.point, radius, radius * .65);
    }
    p.setBrush(Qt::NoBrush);
    int pulses = 0;
    for (const auto &link : m_links)
    {
        const auto &a = m_projected[link.a], b = m_projected[link.b];
        if (!a.visible && !b.visible)
            continue;
        // A clipped endpoint must not reuse the last valid projected position.
        if (a.depth <= std::max(5.f, m_distance * .025f) || b.depth <= std::max(5.f, m_distance * .025f))
            continue;
        const bool related = active >= 0 && (link.a == active || link.b == active);
        const auto color = link.manual ? t.star : workStageColor(m_stars[link.b].metadata.stage);
        const int opacity = related ? 185 : active >= 0 ? 18 : link.manual ? 100 : 52;
        const auto path = linkPath(link);
        if (related)
        {
            p.setPen(QPen(alpha(color, 24), 5));
            p.drawPath(path);
        }
        p.setPen(QPen(alpha(color, opacity), related ? 1.3 : .8, link.manual ? Qt::DashLine : Qt::SolidLine));
        p.drawPath(path);
        if (related && m_pulse >= 0 && pulses++ < 24)
        {
            // Symmetric glints emphasize association; they do not imply a directed relation.
            const float t = std::clamp(float(m_clock.elapsed() - m_pulse) / 720, 0.f, 1.f);
            p.setPen(Qt::NoPen);
            p.setBrush(alpha(color, int(210 * std::sin(t * 3.14159265f))));
            p.drawEllipse(path.pointAtPercent(t), 2.4, 2.4);
            p.drawEllipse(path.pointAtPercent(1 - t), 2.4, 2.4);
            p.setBrush(Qt::NoBrush);
        }
    }
    for (const int i : m_order)
    {
        const auto &s = m_stars[i];
        const auto &v = m_projected[i];
        if (!v.visible)
            continue;
        const bool lit = active < 0 || m_highlight[i];
        const auto color = i == 0 ? t.star : workStageColor(s.metadata.stage);
        const float haloRadius = v.radius * (i == active ? 4.8f : 3.4f);
        QRadialGradient halo(v.point, haloRadius);
        halo.setColorAt(0, alpha(color, lit ? 145 : 25));
        halo.setColorAt(.3, alpha(color, lit ? 48 : 8));
        halo.setColorAt(1, Qt::transparent);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(v.point, haloRadius, haloRadius);
        p.setBrush(alpha(color, lit ? 235 : 58));
        p.drawEllipse(v.point, v.radius, v.radius);
        p.setBrush(alpha(ink ? t.paper : t.heading, lit ? 230 : 55));
        p.drawEllipse(v.point, v.radius * .36, v.radius * .36);
        if (s.key.kind == ItemKind::Folder)
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(alpha(color, lit ? 140 : 35), .8));
            const QRectF ring(v.point.x() - v.radius * 1.8, v.point.y() - v.radius * .65, v.radius * 3.6,
                              v.radius * 1.3);
            p.save();
            p.translate(v.point);
            p.rotate(-28);
            p.translate(-v.point);
            p.drawEllipse(ring);
            p.restore();
        }
        if (i == active)
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(alpha(color, 200), 1));
            p.drawEllipse(v.point, v.radius + 7, v.radius + 7);
            if (m_pulse >= 0)
            {
                const float t = std::clamp(float(m_clock.elapsed() - m_pulse) / 720, 0.f, 1.f);
                p.setPen(QPen(alpha(color, int(100 * (1 - t))), 1));
                p.drawEllipse(v.point, v.radius + 8 + t * 27, v.radius + 8 + t * 27);
            }
        }
    }
    QList<int> labels = m_order;
    std::reverse(labels.begin(), labels.end());
    std::stable_sort(labels.begin(), labels.end(), [&](int a, int b) {
        auto rank = [&](int i) {
            return i == active                               ? 0
                   : m_highlight[i] && active >= 0           ? 1
                   : m_stars[i].key.kind == ItemKind::Folder ? 2
                                                             : 3;
        };
        return rank(a) < rank(b);
    });
    QList<QRectF> occupied;
    for (const int i : labels)
    {
        const auto &s = m_stars[i];
        const auto &v = m_projected[i];
        if (!v.visible || occupied.size() >= 60 || (active >= 0 && !m_highlight[i]))
            continue;
        if (s.key.kind == ItemKind::Note && i != active && !m_highlight[i] &&
            (nodeCount() > 12 && v.radius < 4.1))
            continue;
        const QFont font(NocturneUi::sansFamily(), s.key.kind == ItemKind::Folder ? 10 : 9);
        const QFontMetricsF metrics(font);
        const QString label = metrics.elidedText(s.title, Qt::ElideRight, 174);
        const qreal w = metrics.horizontalAdvance(label) + 16;
        const QRectF box(v.point.x() - w / 2, v.point.y() + v.radius + 10, w, metrics.height() + 6);
        if (!rect().contains(box.toAlignedRect()))
            continue;
        bool overlaps = false;
        for (const auto &used : occupied)
            overlaps |= used.adjusted(-5, -3, 5, 3).intersects(box);
        if (overlaps && i != active)
            continue;
        occupied.append(box);
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(t.paper, i == active ? 240 : 190));
        p.drawRoundedRect(box, 6, 6);
        p.setFont(font);
        p.setPen(i == active || s.key.kind == ItemKind::Folder ? t.heading : t.muted);
        p.drawText(box, Qt::AlignCenter, label);
    }
    p.setOpacity(1);
    p.setFont(QFont(NocturneUi::sansFamily(), 9));
    if (active >= 0)
    {
        const auto &s = m_stars[active];
        const QString detail = stageLabel(s.metadata.stage) + "  ·  " + purposeLabel(s.metadata.purpose) +
                               QStringLiteral("  ·  %1 个相邻节点").arg(s.adjacent.size());
        p.setPen(t.text);
        p.drawText(QRect(22, height() - 32, width() - 44, 22), Qt::AlignLeft, detail);
    }
}

StarMapView::StarMapView(QWidget *parent) : QWidget(parent)
{
    setObjectName("starMapView");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new QWidget(this);
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(18, 12, 18, 12);
    m_summary = new QLabel(QStringLiteral("资料星图"), header);
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setObjectName("starMapSummary");
    row->addWidget(m_summary, 1);
    m_showNotes = new QCheckBox(QStringLiteral("显示笔记"), header);
    m_showNotes->setObjectName("starMapShowNotes");
    m_showNotes->setChecked(true);
    row->addWidget(m_showNotes);
    auto *reduce = new QCheckBox(QStringLiteral("减少动效"), header);
    reduce->setObjectName("starMapReduceMotion");
    reduce->setChecked(QSettings().value("appearance/starMapReducedMotion", false).toBool());
    row->addWidget(reduce);
    auto *fit = new QPushButton(QStringLiteral("适应画布"), header);
    fit->setObjectName("starMapFitButton");
    row->addWidget(fit);
    layout->addWidget(header);
    m_canvas = new StarMapCanvas(this);
    m_canvas->setMotionEnabled(!reduce->isChecked());
    layout->addWidget(m_canvas, 1);
    auto later = [this](ItemKey key, void (StarMapView::*signal)(ItemKey)) {
        QTimer::singleShot(0, this, [this, key, signal] { (this->*signal)(key); });
    };
    m_canvas->open = [later](ItemKey key) { later(key, &StarMapView::openRequested); };
    m_canvas->attributes = [later](ItemKey key) { later(key, &StarMapView::attributesRequested); };
    m_canvas->relations = [later](ItemKey key) { later(key, &StarMapView::relationsRequested); };
    connect(fit, &QPushButton::clicked, m_canvas, &StarMapCanvas::fit);
    connect(reduce, &QCheckBox::toggled, this, [this](bool value) {
        QSettings().setValue("appearance/starMapReducedMotion", value);
        m_canvas->setMotionEnabled(!value);
    });
    auto *legend = new QLabel(this);
    legend->setObjectName("starMapLegend");
    m_legend = legend;
    updateLegend();
    legend->setContentsMargins(18, 8, 18, 10);
    legend->setWordWrap(true);
    layout->addWidget(legend);
    connect(m_showNotes, &QCheckBox::toggled, this, &StarMapView::notesVisibilityChanged);
}
void StarMapView::updateLegend()
{
    QString text;
    for (const auto stage : workStages())
        text += QString("<span style='color:%1'>● %2</span>　")
                    .arg(workStageColor(stage).name(), stageLabel(stage));
    m_legend->setText(text + QStringLiteral("<br>实线：目录归属　虚线：手动关联　｜　拖动旋转 · "
                                            "Shift／中键平移 · 滚轮缩放 · 单击聚焦 · 双击打开 · 右键管理"));
}
void StarMapView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange && m_legend)
        updateLegend();
}
void StarMapView::releaseScene()
{
    m_canvas->release();
}
int StarMapView::nodeCount() const
{
    return m_canvas->nodeCount();
}
int StarMapView::manualEdgeCount() const
{
    return m_canvas->manualEdgeCount();
}
QPoint StarMapView::viewportPosition(ItemKey key) const
{
    return m_canvas->position(key);
}
void StarMapView::hideEvent(QHideEvent *event)
{
    releaseScene();
    QWidget::hideEvent(event);
}
void StarMapView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] {
        if (isVisible() && !window()->isMinimized() && !m_canvas->loaded())
            emit sceneRequested();
    });
}
void StarMapView::setCatalog(const QList<FolderRecord> &folders, const QList<NoteSummary> &notes,
                             const QList<ItemRelation> &relations, const QString &scope)
{
    if (!isVisible() || window()->isMinimized())
        return;
    m_canvas->setCatalog(folders, notes, relations, m_showNotes->isChecked());
    const auto total = folders.size() + (m_showNotes->isChecked() ? notes.size() : 0);
    m_summary->setText(
        QStringLiteral("%1 · %2 个节点 · %3 条关联%4%5")
            .arg(scope)
            .arg(nodeCount())
            .arg(manualEdgeCount())
            .arg(total > NodeLimit ? QStringLiteral("（仅显示前 800 个，请缩小筛选范围）") : QString())
            .arg(m_canvas->edgesLimited() ? QStringLiteral("（部分连线隐藏，请缩小范围）") : QString()));
}

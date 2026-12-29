#include "StarMapView.h"
#include "NocturneStyle.h"
#include "NotebookTree.h"
#include <QApplication>
#include <QBitArray>
#include <QCheckBox>
#include <QDateTime>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector3D>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <optional>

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
    QString excerpt;
    QDateTime updated;
    QList<int> children, adjacent;
    int parent = 0;
    int notes = 0;          // direct notes, whether drawn or not
    float disc = 0;         // radius of the notes around a group
    float extent = 20;      // radius of the whole family
    QPointF core;           // this star within its family
    QPointF tilt;           // slope of the family's plane
    bool folder() const
    {
        return key.kind == ItemKind::Folder;
    }
};
struct StarInfo
{
    ItemKey key;
    QString title, path, excerpt;
    EffectiveMetadata metadata;
    QDateTime updated;
    int notes = 0, folders = 0;
    QList<int> stages;
    QList<QPair<ItemKey, QString>> related;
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
struct Circle
{
    QPointF centre;
    float radius;
};
quint32 scatter(qint64 id)
{
    return quint32(quint64(id + 11) * 2654435761u >> 5);
}
float signedNoise(qint64 id, int shift)
{
    return float((scatter(id) >> shift) % 2048) / 1024.f - 1.f;
}
// Largest first along a widening spiral: nothing overlaps, and the same
// catalogue always produces the same sky.
float pack(QList<Circle> &circles, double wide, double high)
{
    double turn = 0;
    for (int i = 0; i < circles.size(); ++i)
    {
        auto &circle = circles[i];
        for (double t = i ? turn * .55 : 0;; t += .55 / (1 + t * .12))
        {
            const double reach = t * 7;
            circle.centre = {std::cos(t) * reach * wide, std::sin(t) * reach * high};
            bool free = true;
            for (int k = 0; k < i && free; ++k)
            {
                const auto gap = circle.centre - circles[k].centre;
                free = std::hypot(gap.x(), gap.y()) >= circle.radius + circles[k].radius;
            }
            if (free)
            {
                turn = t;
                break;
            }
        }
    }
    if (circles.isEmpty())
        return 0;
    double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9, extent = 0;
    for (const auto &circle : std::as_const(circles))
    {
        left = std::min(left, circle.centre.x() - circle.radius);
        right = std::max(right, circle.centre.x() + circle.radius);
        top = std::min(top, circle.centre.y() - circle.radius);
        bottom = std::max(bottom, circle.centre.y() + circle.radius);
    }
    for (auto &circle : circles)
    {
        circle.centre -= QPointF((left + right) / 2, (top + bottom) / 2);
        extent = std::max(extent, std::hypot(circle.centre.x(), circle.centre.y()) + circle.radius);
    }
    return float(extent);
}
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
    std::function<void()> selected;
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
        m_match = {};
        m_labels = {};
        m_hover = m_selected = m_dragNode = -1;
        m_manualEdges = 0;
        m_edgesLimited = false;
        m_pressed = false;
        unsetCursor();
        update();
        if (selected)
            selected();
    }
    std::optional<StarInfo> info() const
    {
        if (m_selected < 0 || (m_selected == 0 && !m_stars[0].notes))
            return std::nullopt;
        const auto &star = m_stars[m_selected];
        StarInfo result{star.key, star.title, {}, star.excerpt, star.metadata, star.updated, 0, 0, {0, 0, 0, 0, 0}, {}};
        QStringList path;
        for (int walk = star.parent; walk > 0; walk = m_stars[walk].parent)
            path.prepend(m_stars[walk].title);
        result.path = path.join(QStringLiteral(" / "));
        if (star.folder())
        {
            std::function<void(int)> gather = [&](int i) {
                result.notes += m_stars[i].notes;
                for (const int child : m_stars[i].children)
                    if (m_stars[child].folder())
                    {
                        if (m_selected)
                        {
                            ++result.folders;
                            gather(child);
                        }
                    }
                    else
                    {
                        ++result.stages[int(m_stars[child].metadata.stage)];
                        if (!result.updated.isValid() || m_stars[child].updated > result.updated)
                            result.updated = m_stars[child].updated;
                    }
            };
            gather(m_selected);
        }
        for (const auto &link : m_links)
            if (link.manual && (link.a == m_selected || link.b == m_selected))
            {
                const auto &other = m_stars[link.a == m_selected ? link.b : link.a];
                result.related.append({other.key, other.title});
            }
        return result;
    }
    QList<int> stageCounts() const
    {
        QList<int> counts{0, 0, 0, 0, 0};
        for (int i = 1; i < m_stars.size(); ++i)
            ++counts[int(m_stars[i].metadata.stage)];
        return counts;
    }
    int setFilter(const QString &query, std::optional<WorkStage> stage)
    {
        m_query = query.simplified();
        m_stage = stage;
        const int found = match();
        update();
        return found;
    }
    void nextMatch()
    {
        for (int step = 1; step <= m_stars.size(); ++step)
        {
            const int i = (std::max(0, m_selected) + step) % int(m_stars.size());
            if (i > 0 && filtering() && m_match[i])
            {
                focusStar(i);
                return;
            }
        }
    }
    void focusKey(ItemKey key)
    {
        focusStar(m_index.value(key, -1));
    }
    void clearSelection()
    {
        m_selected = m_hover = -1;
        highlight();
        update();
        if (selected)
            selected();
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
        // Editing a star's attributes rebuilds the scene; stay where the reader was.
        const bool stay = m_selected > 0 && !m_fitted;
        const auto kept = stay ? m_stars[m_selected].key : ItemKey{};
        const auto keptDistance = m_distance;
        const auto keptYaw = m_yaw, keptPitch = m_pitch;
        release();
        MetadataResolver resolver(folders);
        m_stars.append({{ItemKind::Folder, 0}, QStringLiteral("未分组"), {}, {}});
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
        for (const auto &note : notes)
        {
            ++m_stars[m_index.value({ItemKind::Folder, note.folderId}, 0)].notes;
            if (!showNotes)
                continue;
            const auto before = m_stars.size();
            add({ItemKind::Note, note.id}, {ItemKind::Folder, note.folderId}, noteLabel(note),
                resolver.resolve(note.metadata, note.folderId));
            if (m_stars.size() > before)
            {
                m_stars.last().excerpt = note.excerpt.simplified().left(140);
                m_stars.last().updated = note.updatedAt;
            }
        }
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
                const auto &one = m_stars[a], &two = m_stars[b];
                if (one.updated != two.updated)
                    return one.updated > two.updated;
                const int order = QString::compare(one.title, two.title, Qt::CaseInsensitive);
                return order ? order < 0 : one.key < two.key;
            });
        // Families are packed from the inside out, then set down from the outside in.
        std::function<void(int)> measure = [&](int i) {
            QList<int> groups;
            int orbiting = 0;
            for (const int child : m_stars[i].children)
                if (m_stars[child].folder())
                {
                    measure(child);
                    groups.append(child);
                }
                else
                    ++orbiting;
            auto &star = m_stars[i];
            star.disc = orbiting ? 15.f + 9.5f * std::sqrt(orbiting + .5f) : 14.f;
            std::sort(groups.begin(), groups.end(), [&](int a, int b) {
                return m_stars[a].extent != m_stars[b].extent ? m_stars[a].extent > m_stars[b].extent
                                                              : m_stars[a].key < m_stars[b].key;
            });
            QList<Circle> circles;
            const bool core = i || star.notes;
            if (core)
                circles.append({{}, std::max(star.disc, 34.f) + 17});
            for (const int group : groups)
                circles.append({{}, m_stars[group].extent + 5});
            star.extent = pack(circles, i ? 1.05 : 1.22, i ? 1. : .98);
            star.core = core ? circles.takeFirst().centre : QPointF();
            // Until placed, a child keeps its spot within the family here.
            for (int k = 0; k < groups.size(); ++k)
                m_stars[groups[k]].position = QVector3D(circles[k].centre.x(), circles[k].centre.y(), 0);
        };
        measure(0);
        std::function<void(int, QVector3D)> place = [&](int i, QVector3D centre) {
            const auto id = m_stars[i].key.id;
            const QVector3D heart = centre + QVector3D(m_stars[i].core.x(), m_stars[i].core.y(), 0);
            m_stars[i].position = heart;
            m_stars[i].tilt = {signedNoise(id, 3) * .34, signedNoise(id, 9) * .30};
            int k = 0;
            const auto children = m_stars[i].children;
            for (const int child : children)
            {
                auto &star = m_stars[child];
                if (star.folder())
                {
                    const QVector3D offset = star.position;
                    place(child, centre + offset + QVector3D(0, 0, signedNoise(star.key.id, 5) * (i ? 16 : 46)));
                    continue;
                }
                const float reach = 15.f + 9.5f * std::sqrt(k + .5f);
                const float angle = GoldenAngle * k++ + scatter(id) % 360 * .017453293f;
                const QPointF at(std::cos(angle) * reach, std::sin(angle) * reach);
                star.position = heart + QVector3D(at.x(), at.y(),
                                                  at.x() * m_stars[i].tilt.x() + at.y() * m_stars[i].tilt.y() +
                                                      signedNoise(star.key.id, 7) * 5);
            }
        };
        place(0, {});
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
        match();
        if (stay && m_index.contains(kept))
        {
            m_yaw = keptYaw;
            m_pitch = keptPitch;
            m_selected = m_index.value(kept);
            m_target = m_stars[m_selected].position;
            m_distance = keptDistance;
            m_fitted = false;
            highlight();
            project();
            if (selected)
                selected();
        }
        else if (m_motion)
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
        m_yaw = -.20f;
        m_pitch = -.36f;
        const float focal = height() * 1.05f;
        const float roomX = std::max(40.f, width() * .5f - 46);
        const float roomY = std::max(40.f, height() * .5f - 40);
        m_target = {};
        m_fitDistance = 140;
        // Perspective shifts the balance, so centre and distance settle together.
        for (int pass = 0; pass < 4; ++pass)
        {
            float left = 1e9, right = -1e9, top = 1e9, bottom = -1e9, near = -1e9, far = 1e9;
            for (int i = 0; i < m_stars.size(); ++i)
            {
                if (!shown(i))
                    continue;
                const auto &star = m_stars[i];
                const auto at = rotate(star.position - m_target);
                const float room = star.folder() ? std::max(star.disc, 30.f) : 4;
                left = std::min(left, at.x() - room);
                right = std::max(right, at.x() + room);
                bottom = std::min(bottom, at.y() - room - 14);
                top = std::max(top, at.y() + room);
                near = std::max(near, at.z());
                far = std::min(far, at.z());
            }
            if (left > right)
                break;
            m_target += unrotate({(left + right) / 2, (top + bottom) / 2, (near + far) / 2});
            m_fitDistance = 0;
            for (int i = 0; i < m_stars.size(); ++i)
            {
                if (!shown(i))
                    continue;
                const auto &star = m_stars[i];
                const auto at = rotate(star.position - m_target);
                const float room = star.folder() ? std::max(star.disc, 30.f) + 8 : 6;
                m_fitDistance = std::max(m_fitDistance,
                                         at.z() + std::max((std::abs(at.x()) + room) * focal / roomX,
                                                           (std::abs(at.y()) + room) * focal / roomY));
            }
        }
        // A handful of notes should not be blown up to fill the window.
        m_fitDistance = std::max({140.f, m_fitDistance, focal / 2.6f});
        m_distance = m_fitDistance;
        m_pan = {};
        m_fitted = true;
        project();
        update();
        if (selected)
            selected();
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
        const float before = m_distance;
        m_distance = std::clamp(m_distance / factor, m_fitDistance * .08f, m_fitDistance * 3.f);
        // Zoom toward what is under the pointer rather than the middle of the window.
        const auto from = event->position() - QPointF(width() * .5, height() * .5);
        m_pan = from - (from - m_pan) * (before / m_distance);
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
            // A group takes its whole family along.
            const auto step = unrotate(QVector3D(delta.x() / scale, -delta.y() / scale, 0));
            std::function<void(int)> shift = [&](int i) {
                m_stars[i].position += step;
                for (const int child : m_stars[i].children)
                    if (i || !m_stars[child].folder())
                        shift(child);
            };
            shift(m_dragNode);
            if (m_selected != m_dragNode)
            {
                m_selected = m_dragNode;
                highlight();
                if (selected)
                    selected();
            }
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
                clearSelection();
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
        QWidget::leaveEvent(event);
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
        menu.addAction(key.kind == ItemKind::Folder ? QStringLiteral("只看这个分组") : QStringLiteral("打开笔记"), [this, key] {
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
        NocturneUi::dressMenu(&menu);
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
            clearSelection();
        }
        else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_selected > 0 && open)
            open(m_stars[m_selected].key);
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
            const auto &star = m_stars[i];
            p.radius = star.folder() ? (3.6f + std::min(4.f, std::sqrt(float(star.notes)) * .55f)) *
                                           std::clamp(p.scale, .62f, 1.7f)
                                     : std::clamp(2.1f * p.scale, 1.35f, 5.f);
            const int margin = star.folder() ? int(star.disc * p.scale) + 60 : 12;
            p.visible = shown(i) && rect().adjusted(-margin, -margin, margin, margin).contains(p.point.toPoint());
        }
        std::sort(m_order.begin(), m_order.end(),
                  [&](int a, int b) { return m_projected[a].depth > m_projected[b].depth; });
    }
    // The root only appears when loose notes give it something to hold.
    bool shown(int i) const
    {
        return i > 0 || m_stars[0].notes > 0;
    }
    bool filtering() const
    {
        return !m_query.isEmpty() || m_stage;
    }
    int match()
    {
        m_match.resize(m_stars.size());
        m_match.fill(false);
        int found = 0;
        if (filtering())
            for (int i = 1; i < m_stars.size(); ++i)
                if ((m_query.isEmpty() || m_stars[i].title.contains(m_query, Qt::CaseInsensitive)) &&
                    (!m_stage || m_stars[i].metadata.stage == *m_stage))
                {
                    m_match.setBit(i);
                    ++found;
                }
        return found;
    }
    int hit(QPointF point) const
    {
        int best = -1;
        double nearest = 1e9;
        for (int i = 0; i < m_stars.size(); ++i)
        {
            const auto &p = m_projected[i];
            const double distance = QLineF(p.point, point).length();
            if (p.visible && distance < nearest &&
                distance < (m_stars[i].folder() ? std::max(12.f, p.radius + 6) : std::max(8.f, p.radius + 4)))
            {
                best = i;
                nearest = distance;
            }
        }
        if (best < 0)
            for (const auto &label : m_labels)
                if (label.first.contains(point))
                    return label.second;
        return best;
    }
    void highlight()
    {
        m_highlight.fill(false);
        if (m_selected < 0)
            return;
        m_highlight.setBit(m_selected);
        for (const int neighbor : m_stars[m_selected].adjacent)
            m_highlight.setBit(neighbor);
    }
    void setHover(int node)
    {
        if (m_hover == node)
            return;
        m_hover = node;
        if (node >= 0)
            setCursor(Qt::PointingHandCursor);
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
        // A group fills about half the height; a note comes close enough to name its neighbours.
        const auto &star = m_stars[node];
        const float scale = star.folder() ? std::clamp(height() * .27f / std::max(20.f, star.disc), 1.f, 2.7f) : 2.9f;
        m_toDistance = std::min(m_distance, height() * 1.05f / scale);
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
        if (selected)
            selected();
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
    // A circle lying in the scene, seen from here.
    QPolygonF ring(const QVector3D &centre, float radius, QPointF tilt, int steps) const
    {
        QPolygonF shape;
        const float focal = height() * 1.05f;
        const QPointF middle(width() * .5 + m_pan.x(), height() * .5 + m_pan.y());
        for (int i = 0; i <= steps; ++i)
        {
            const float angle = 6.2831853f * i / steps;
            const float x = std::cos(angle) * radius, y = std::sin(angle) * radius;
            const auto at = rotate(centre + QVector3D(x, y, x * tilt.x() + y * tilt.y()) - m_target);
            const float distance = m_distance - at.z();
            if (distance < std::max(5.f, m_distance * .05f))
                return {};
            shape.append(middle + QPointF(at.x(), -at.y()) * (focal / distance));
        }
        return shape;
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
    QBitArray m_highlight, m_match;
    QList<QPair<QRectF, int>> m_labels;
    QString m_query;
    std::optional<WorkStage> m_stage;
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
    QRadialGradient sky(width() * .5, height() * .5, std::max(width(), height()) * .66);
    sky.setColorAt(0, alpha(t.glow, ink ? 50 : 92));
    sky.setColorAt(.6, alpha(t.glow, ink ? 18 : 34));
    sky.setColorAt(1, alpha(t.glow, 0));
    p.fillPath(sheet, sky);
    p.setClipPath(sheet);
    // Background dust stays far fainter than any note, so nothing on the map is a decoy.
    p.setPen(Qt::NoPen);
    for (quint32 i = 0; i < 110; ++i)
    {
        const quint32 seed = (i + 1) * 2654435761u;
        p.setBrush(alpha(t.star, 14 + seed % 26));
        p.drawEllipse(QPointF((seed % 10007) / 10007. * width(), ((seed >> 8) % 9973) / 9973. * height()), .6, .6);
    }
    m_labels.clear();
    if (!loaded())
        return;
    if (nodeCount() == 0)
    {
        QFont font(NocturneUi::serifFamily());
        font.setPixelSize(19);
        p.setFont(font);
        p.setPen(t.muted);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("这片天空还没有星\n写下一篇笔记，它就会在这里亮起来"));
        return;
    }
    const float reveal = m_reveal >= 0 ? smooth(float(m_clock.elapsed() - m_reveal) / 450) : 1;
    p.setOpacity(.15 + .85 * reveal);
    p.setBrush(Qt::NoBrush);
    // Chart rings lie in the plane of the catalogue and turn with it.
    const float reach = m_stars[0].extent;
    for (const float part : {.4f, .74f, 1.08f})
    {
        p.setPen(QPen(alpha(t.star, part > 1 ? 34 : 20), .8, part > 1 ? Qt::SolidLine : Qt::DotLine));
        p.drawPolyline(ring({}, reach * part, {}, 120));
    }
    const auto inner = ring({}, reach * 1.08f, {}, 72), outer = ring({}, reach * 1.105f, {}, 72);
    p.setPen(QPen(alpha(t.star, 46), .8));
    if (inner.size() == outer.size())
        for (int i = 0; i + 1 < inner.size(); i += 2)
            p.drawLine(inner[i], i % 6 ? (inner[i] + outer[i]) / 2 : outer[i]);

    const int active = m_selected;
    const bool filter = filtering();
    auto lit = [&](int i) {
        return i == active || i == m_hover || (filter ? bool(m_match[i]) : active < 0 || m_highlight[i]);
    };
    // Each group's disc: soft light, then the edge of its reach.
    for (const int i : std::as_const(m_order))
    {
        const auto &star = m_stars[i];
        const auto &at = m_projected[i];
        if (!at.visible || !star.folder())
            continue;
        const bool bright = lit(i);
        const auto tone = i ? workStageColor(star.metadata.stage) : t.star;
        const auto edge = ring(star.position, star.disc + 6, star.tilt, star.disc * at.scale > 90 ? 72 : 40);
        if (edge.isEmpty())
            continue;
        const auto box = edge.boundingRect();
        QRadialGradient light(QPointF(0, 0), 1);
        light.setColorAt(0, alpha(tone, bright ? ink ? 46 : 62 : 14));
        light.setColorAt(.5, alpha(tone, bright ? ink ? 20 : 22 : 5));
        light.setColorAt(1, alpha(tone, 0));
        p.save();
        p.translate(box.center());
        p.scale(box.width() * .62, box.height() * .62);
        p.setPen(Qt::NoPen);
        p.setBrush(light);
        p.drawEllipse(QPointF(), 1, 1);
        p.restore();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(alpha(tone, i == active ? 130 : bright ? 44 : 14), i == active ? 1.1 : .8));
        p.drawPolyline(edge);
    }
    p.setBrush(Qt::NoBrush);
    int pulses = 0;
    for (const auto &link : std::as_const(m_links))
    {
        const auto &a = m_projected[link.a], &b = m_projected[link.b];
        const bool related = active >= 0 && (link.a == active || link.b == active);
        const bool family = !link.manual && m_stars[link.b].folder();
        // The disc already says which notes belong to a group.
        if ((!link.manual && !family) || (family && link.a == 0) || (!a.visible && !b.visible))
            continue;
        // A clipped endpoint must not reuse the last valid projected position.
        if (a.depth <= std::max(5.f, m_distance * .025f) || b.depth <= std::max(5.f, m_distance * .025f))
            continue;
        const auto color = link.manual ? t.accent : t.star;
        const int opacity = related ? link.manual ? 210 : 120 : active >= 0 || filter ? 26 : link.manual ? 120 : 62;
        const auto path = linkPath(link);
        if (related && link.manual)
        {
            p.setPen(QPen(alpha(color, 30), 5));
            p.drawPath(path);
        }
        p.setPen(QPen(alpha(color, opacity), related ? 1.4 : .9, link.manual ? Qt::DashLine : Qt::SolidLine));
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
    const auto now = QDateTime::currentDateTimeUtc();
    for (const int i : std::as_const(m_order))
    {
        const auto &s = m_stars[i];
        const auto &v = m_projected[i];
        if (!v.visible)
            continue;
        const bool bright = lit(i);
        const auto color = i ? workStageColor(s.metadata.stage) : t.star;
        if (!s.folder())
        {
            const auto age = s.updated.isValid() ? s.updated.daysTo(now) : 60;
            const int strength = !bright ? 46 : age <= 7 ? 255 : age <= 30 ? 205 : 150;
            p.setPen(Qt::NoPen);
            if (bright && age <= 7)
            {
                p.setBrush(alpha(color, 46));
                p.drawEllipse(v.point, v.radius * 2.5, v.radius * 2.5);
            }
            p.setBrush(alpha(age <= 7 && !ink ? color.lighter(118) : color, strength));
            p.drawEllipse(v.point, v.radius, v.radius);
            if (filter && m_match[i])
            {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(alpha(t.accent, 220), 1.1));
                p.drawEllipse(v.point, v.radius + 4, v.radius + 4);
            }
        }
        else
        {
            const float halo = v.radius * 3.2f;
            QRadialGradient light(v.point, halo);
            light.setColorAt(0, alpha(color, bright ? 170 : 34));
            light.setColorAt(.35, alpha(color, bright ? 52 : 10));
            light.setColorAt(1, alpha(color, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(light);
            p.drawEllipse(v.point, halo, halo);
            // Four-pointed cores set groups apart from the round notes.
            const qreal r = v.radius * 1.75, w = v.radius * .42;
            QPainterPath spike;
            for (int k = 0; k < 8; ++k)
            {
                const double angle = k * .78539816 - 1.5707963;
                const QPointF corner = v.point + QPointF(std::cos(angle), std::sin(angle)) * (k % 2 ? w : r);
                k ? spike.lineTo(corner) : spike.moveTo(corner);
            }
            spike.closeSubpath();
            p.setBrush(alpha(color, bright ? 255 : 80));
            p.drawPath(spike);
            p.setBrush(alpha(ink ? t.paper : t.heading, bright ? 245 : 70));
            p.drawEllipse(v.point, v.radius * .36, v.radius * .36);
        }
        if (i == active || i == m_hover)
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(i == active ? t.accent : alpha(t.heading, 150), 1.2));
            const qreal r = (s.folder() ? v.radius * 1.75 : v.radius) + 6;
            p.drawEllipse(v.point, r, r);
            if (i == active && m_pulse >= 0)
            {
                const float t2 = std::clamp(float(m_clock.elapsed() - m_pulse) / 720, 0.f, 1.f);
                p.setPen(QPen(alpha(t.accent, int(110 * (1 - t2))), 1));
                p.drawEllipse(v.point, r + t2 * 27, r + t2 * 27);
            }
        }
    }

    // Names: what the reader points at, then its neighbours, then groups by size, then close notes.
    QList<int> labels = m_order;
    auto rank = [&](int i) {
        return i == m_hover || i == active      ? 0
               : filter && m_match[i]           ? 1
               : m_stars[i].folder()            ? 2
               : active >= 0 && m_highlight[i]  ? 3
                                                : 4;
    };
    std::sort(labels.begin(), labels.end(), [&](int a, int b) {
        const int one = rank(a), two = rank(b);
        if (one != two)
            return one < two;
        if (m_stars[a].extent != m_stars[b].extent)
            return m_stars[a].extent > m_stars[b].extent;
        return m_stars[a].updated != m_stars[b].updated ? m_stars[a].updated > m_stars[b].updated : a < b;
    });
    QFont groupFont(NocturneUi::sansFamily()), noteFont(NocturneUi::sansFamily()), countFont(NocturneUi::instrumentFamily());
    groupFont.setPixelSize(13);
    groupFont.setWeight(QFont::Medium);
    noteFont.setPixelSize(12);
    countFont.setPixelSize(12);
    const QFontMetricsF groupMetrics(groupFont), noteMetrics(noteFont), countMetrics(countFont);
    const QRectF bounds = QRectF(rect()).adjusted(6, 6, -6, -6);
    for (const int i : std::as_const(labels))
    {
        const auto &s = m_stars[i];
        const auto &v = m_projected[i];
        const int order = rank(i);
        if (!v.visible || m_labels.size() >= 90)
            continue;
        if (order == 4 && (v.scale < 2.f || !lit(i)))
            continue;
        const auto &metrics = s.folder() ? groupMetrics : noteMetrics;
        const QString text = metrics.elidedText(s.title, Qt::ElideRight, order == 0 ? 300 : s.folder() ? 168 : 132);
        const QString count = s.folder() && s.notes ? QString::number(s.notes) : QString();
        const qreal gap = count.isEmpty() ? 0 : countMetrics.horizontalAdvance(count) + 7;
        const QSizeF size(metrics.horizontalAdvance(text) + gap + 12, metrics.height() + 4);
        // Groups are captioned under their disc; notes beside their dot.
        QList<QPointF> spots;
        if (s.folder())
        {
            const auto box = ring(s.position, std::max(s.disc, 16.f) + 6, s.tilt, 24).boundingRect();
            const qreal x = box.isNull() ? v.point.x() : box.center().x();
            const qreal low = box.isNull() ? v.point.y() + 16 : box.bottom(), high = box.isNull() ? v.point.y() - 16 : box.top();
            spots = {{x - size.width() / 2, low + 2},
                     {x - size.width() / 2, high - size.height() - 2},
                     {box.right() + 2, v.point.y() - size.height() / 2},
                     {box.left() - size.width() - 2, v.point.y() - size.height() / 2},
                     {v.point.x() - size.width() / 2, v.point.y() + v.radius * 1.75 + 6}};
        }
        else
            spots = {{v.point.x() + v.radius + 5, v.point.y() - size.height() / 2},
                     {v.point.x() - size.width() / 2, v.point.y() + v.radius + 5},
                     {v.point.x() - v.radius - 5 - size.width(), v.point.y() - size.height() / 2}};
        QRectF chosen;
        for (const auto &spot : std::as_const(spots))
        {
            const QRectF box(spot, size);
            if (!bounds.contains(box))
                continue;
            bool free = true;
            for (const auto &used : std::as_const(m_labels))
                if (used.first.adjusted(-3, -1, 3, 1).intersects(box))
                {
                    free = false;
                    break;
                }
            if (free)
            {
                chosen = box;
                break;
            }
        }
        if (chosen.isNull())
            continue;
        m_labels.append({chosen, i});
        const bool strong = order == 0;
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(strong ? t.panel : t.paper, strong ? 245 : lit(i) ? 165 : 90));
        p.drawRoundedRect(chosen, 6, 6);
        p.setFont(s.folder() ? groupFont : noteFont);
        const auto tone = s.folder() || strong ? t.heading : t.text;
        p.setPen(alpha(tone, lit(i) ? 255 : 120));
        p.drawText(chosen.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        if (!count.isEmpty())
        {
            p.setFont(countFont);
            p.setPen(alpha(t.muted, lit(i) ? 255 : 120));
            p.drawText(chosen.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignRight, count);
        }
    }
}

namespace
{
// How far along a group's notes are, in one line.
class StageBar final : public QWidget
{
  public:
    explicit StageBar(QWidget *parent) : QWidget(parent)
    {
        setFixedHeight(6);
        setObjectName("starStageBar");
    }
    void setCounts(const QList<int> &counts)
    {
        m_counts = counts;
        QStringList words;
        for (const auto stage : workStages())
            if (const int count = counts.value(int(stage)))
                words.append(stageLabel(stage) + QStringLiteral(" %1").arg(count));
        setToolTip(words.join(QStringLiteral("，")));
        setAccessibleName(QStringLiteral("阶段分布：") + toolTip());
        setVisible(!words.isEmpty());
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        const int total = std::accumulate(m_counts.begin(), m_counts.end(), 0);
        if (!total)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(rect(), 3, 3);
        p.setClipPath(shape);
        qreal x = 0;
        for (const auto stage : workStages())
        {
            const qreal width = this->width() * qreal(m_counts.value(int(stage))) / total;
            if (width > 0)
                p.fillRect(QRectF(x, 0, std::max(1., width - 1.5), height()), workStageColor(stage));
            x += width;
        }
    }

  private:
    QList<int> m_counts;
};
QString ago(const QDateTime &moment)
{
    if (!moment.isValid())
        return {};
    const auto local = moment.toLocalTime();
    const auto days = local.date().daysTo(QDate::currentDate());
    return days <= 0  ? QStringLiteral("今天 ") + local.toString("HH:mm")
           : days == 1 ? QStringLiteral("昨天 ") + local.toString("HH:mm")
           : days < 30 ? QStringLiteral("%1 天前").arg(days)
                       : local.toString(QStringLiteral("yyyy 年 M 月 d 日"));
}
QIcon dot(const QColor &color)
{
    QPixmap image(24, 24);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QPointF(6, 6), 4, 4);
    return image;
}
} // namespace

// What the selected star is and what can be done with it, without leaving the map.
class StarMapCard final : public QFrame
{
  public:
    explicit StarMapCard(QWidget *parent) : QFrame(parent)
    {
        setObjectName("starMapCard");
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(18, 14, 14, 14);
        column->setSpacing(8);
        auto *top = new QHBoxLayout;
        m_path = new QLabel(this);
        m_path->setObjectName("starCardNote");
        m_path->setTextFormat(Qt::PlainText);
        m_path->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        top->addWidget(m_path, 1);
        auto *away = new QToolButton(this);
        away->setObjectName("starCardClose");
        away->setAccessibleName(QStringLiteral("取消选中"));
        away->setToolTip(QStringLiteral("取消选中 · Esc"));
        away->setFixedSize(26, 26);
        NocturneUi::setGlyph(away, NocturneUi::Glyph::Close);
        away->setIconSize({14, 14});
        top->addWidget(away);
        column->addLayout(top);
        m_title = text("starCardTitle", column);
        m_state = text("starCardNote", column);
        m_bar = new StageBar(this);
        column->addWidget(m_bar);
        m_excerpt = text("starCardText", column);
        m_links = new QVBoxLayout;
        m_links->setSpacing(1);
        column->addLayout(m_links);
        auto *actions = new QHBoxLayout;
        actions->setContentsMargins(0, 6, 0, 0);
        actions->setSpacing(4);
        m_open = new QPushButton(this);
        m_open->setObjectName("starCardOpen");
        m_open->setProperty("primaryAction", true);
        actions->addWidget(m_open);
        m_tag = new QToolButton(this);
        m_link = new QToolButton(this);
        const QList<std::tuple<QToolButton *, NocturneUi::Glyph, QString, const char *>> tools{
            {m_tag, NocturneUi::Glyph::Tag, QStringLiteral("属性与分类"), "starCardAttributes"},
            {m_link, NocturneUi::Glyph::Link, QStringLiteral("关联资料"), "starCardRelations"}};
        for (const auto &[button, glyph, name, id] : tools)
        {
            button->setObjectName(id);
            button->setToolTip(name);
            button->setAccessibleName(name);
            button->setFixedSize(36, 36);
            NocturneUi::setGlyph(button, glyph);
            actions->addWidget(button);
        }
        actions->addStretch();
        column->addLayout(actions);
        connect(away, &QToolButton::clicked, this, [this] { dismissed(); });
        connect(m_open, &QPushButton::clicked, this, [this] { opened(m_key); });
        connect(m_tag, &QToolButton::clicked, this, [this] { tagged(m_key); });
        connect(m_link, &QToolButton::clicked, this, [this] { linked(m_key); });
        hide();
    }
    std::function<void()> dismissed;
    std::function<void(ItemKey)> opened, tagged, linked, visited;
    void show(const StarInfo &info)
    {
        const bool folder = info.key.kind == ItemKind::Folder, loose = info.key.id == 0;
        m_key = info.key;
        const auto place = !info.path.isEmpty() ? info.path : folder ? QStringLiteral("分组") : QStringLiteral("未分组");
        m_path->setText(m_path->fontMetrics().elidedText(place, Qt::ElideMiddle, 200));
        m_path->setToolTip(place);
        m_title->setText(info.title.left(80));
        QStringList state;
        if (folder)
        {
            state.append(QStringLiteral("%1 篇笔记").arg(info.notes));
            if (info.folders)
                state.append(QStringLiteral("%1 个子目录").arg(info.folders));
        }
        else
            state.append(stageLabel(info.metadata.stage) +
                         (info.metadata.purpose == MaterialPurpose::Unspecified
                              ? QString()
                              : QStringLiteral("，") + purposeLabel(info.metadata.purpose)));
        if (info.updated.isValid())
            state.append(QStringLiteral("更新于 ") + ago(info.updated));
        m_state->setText(state.join(QStringLiteral("\n")));
        m_bar->setCounts(folder ? info.stages : QList<int>());
        m_excerpt->setText(info.excerpt);
        m_excerpt->setVisible(!info.excerpt.isEmpty());
        while (auto *item = m_links->takeAt(0))
        {
            delete item->widget();
            delete item;
        }
        constexpr int Listed = 4;
        for (int i = 0; i < std::min<int>(Listed, info.related.size()); ++i)
        {
            auto *row = new QPushButton(this);
            row->setObjectName("starCardLink");
            row->setIcon(NocturneUi::icon(info.related[i].first.kind == ItemKind::Folder ? NocturneUi::Glyph::Folder
                                                                                        : NocturneUi::Glyph::Link));
            row->setText(row->fontMetrics().elidedText(info.related[i].second, Qt::ElideRight, 190));
            row->setToolTip(info.related[i].second);
            connect(row, &QPushButton::clicked, this, [this, key = info.related[i].first] {
                QTimer::singleShot(0, this, [this, key] { visited(key); });
            });
            m_links->addWidget(row);
        }
        if (info.related.size() > Listed)
        {
            auto *rest = new QLabel(QStringLiteral("另有 %1 条关联").arg(info.related.size() - Listed), this);
            rest->setObjectName("starCardNote");
            m_links->addWidget(rest);
        }
        m_open->setText(folder ? QStringLiteral("只看这个分组") : QStringLiteral("打开笔记"));
        m_open->setVisible(!loose);
        m_tag->setVisible(!loose);
        m_link->setVisible(!loose);
        QFrame::show();
    }

  private:
    QLabel *text(const char *name, QVBoxLayout *column)
    {
        auto *label = new QLabel(this);
        label->setObjectName(name);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        column->addWidget(label);
        return label;
    }
    ItemKey m_key;
    QLabel *m_path, *m_title, *m_state, *m_excerpt;
    StageBar *m_bar;
    QVBoxLayout *m_links;
    QPushButton *m_open;
    QToolButton *m_tag, *m_link;
};

StarMapView::StarMapView(QWidget *parent) : QWidget(parent)
{
    using namespace NocturneUi;
    setObjectName("starMapView");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new QWidget(this);
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(18, 10, 14, 10);
    row->setSpacing(10);
    auto *title = new QLabel(QStringLiteral("星图"), header);
    title->setObjectName("starMapTitle");
    row->addWidget(title);
    m_summary = new QLabel(header);
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setObjectName("starMapSummary");
    m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(m_summary, 1);
    m_all = new QPushButton(QStringLiteral("查看全部"), header);
    m_all->setObjectName("starMapAll");
    m_all->setProperty("textAction", true);
    m_all->hide();
    row->addWidget(m_all);
    m_matches = new QLabel(header);
    m_matches->setObjectName("starMapMatches");
    row->addWidget(m_matches);
    m_search = new QLineEdit(header);
    m_search->setObjectName("starMapSearch");
    m_search->setPlaceholderText(QStringLiteral("在星图里找"));
    m_search->setAccessibleName(QStringLiteral("在星图里查找分组或笔记，回车依次前往"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(icon(Glyph::Search), QLineEdit::LeadingPosition);
    m_search->setMinimumWidth(120);
    m_search->setMaximumWidth(210);
    row->addWidget(m_search, 1);
    auto *fit = new QPushButton(QStringLiteral("看全貌"), header);
    fit->setObjectName("starMapFitButton");
    fit->setToolTip(QStringLiteral("回到能看见所有星的位置 · Home"));
    setGlyph(fit, Glyph::Constellation);
    row->addWidget(fit);
    layout->addWidget(header);
    m_canvas = new StarMapCanvas(this);
    m_canvas->setAccessibleName(QStringLiteral("笔记与分组的星图"));
    layout->addWidget(m_canvas, 1);
    m_card = new StarMapCard(m_canvas);

    auto *footer = new QWidget(this);
    footer->setObjectName("starMapLegend");
    auto *legend = new QHBoxLayout(footer);
    legend->setContentsMargins(12, 7, 16, 9);
    legend->setSpacing(2);
    for (const auto stage : workStages())
    {
        auto *chip = new QToolButton(footer);
        chip->setObjectName("starStage_" + stageKey(stage));
        chip->setProperty("starStage", true);
        chip->setCheckable(true);
        chip->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        chip->setIconSize({12, 12});
        chip->setToolTip(QStringLiteral("只点亮“%1”，再按一次恢复").arg(stageLabel(stage)));
        legend->addWidget(chip);
        m_stages.insert(int(stage), chip);
        connect(chip, &QToolButton::clicked, this, [this, chip] {
            for (auto *other : std::as_const(m_stages))
                if (other != chip)
                    other->setChecked(false);
            applyFilter();
        });
    }
    legend->addSpacing(10);
    m_help = new QLabel(QStringLiteral("拖动旋转，Shift 平移，滚轮缩放"), footer);
    m_help->setObjectName("starMapHelp");
    m_help->setToolTip(QStringLiteral("单击查看，双击打开，右键管理\n拖动星点可临时挪开，“看全貌”回到起点\n"
                                      "虚线是你建立的关联；越亮的笔记越近期写过"));
    legend->addWidget(m_help);
    legend->addStretch();
    m_showNotes = new QCheckBox(QStringLiteral("显示笔记"), footer);
    m_showNotes->setObjectName("starMapShowNotes");
    m_showNotes->setChecked(true);
    legend->addWidget(m_showNotes);
    legend->addSpacing(12);
    auto *reduce = new QCheckBox(QStringLiteral("减少动效"), footer);
    reduce->setObjectName("starMapReduceMotion");
    reduce->setChecked(QSettings().value("appearance/starMapReducedMotion", false).toBool());
    legend->addWidget(reduce);
    layout->addWidget(footer);
    m_canvas->setMotionEnabled(!reduce->isChecked());

    auto later = [this](ItemKey key, void (StarMapView::*signal)(ItemKey)) {
        QTimer::singleShot(0, this, [this, key, signal] { (this->*signal)(key); });
    };
    m_canvas->open = m_card->opened = [later](ItemKey key) { later(key, &StarMapView::openRequested); };
    m_canvas->attributes = m_card->tagged = [later](ItemKey key) { later(key, &StarMapView::attributesRequested); };
    m_canvas->relations = m_card->linked = [later](ItemKey key) { later(key, &StarMapView::relationsRequested); };
    m_card->visited = [this](ItemKey key) { m_canvas->focusKey(key); };
    m_card->dismissed = [this] { m_canvas->clearSelection(); };
    m_canvas->selected = [this] {
        if (const auto info = m_canvas->info())
        {
            m_card->show(*info);
            placeCard();
        }
        else
            m_card->hide();
    };
    connect(fit, &QPushButton::clicked, m_canvas, &StarMapCanvas::fit);
    connect(m_all, &QPushButton::clicked, this, &StarMapView::scopeClearRequested);
    connect(m_search, &QLineEdit::textChanged, this, &StarMapView::applyFilter);
    connect(m_search, &QLineEdit::returnPressed, this, [this] { m_canvas->nextMatch(); });
    connect(reduce, &QCheckBox::toggled, this, [this](bool value) {
        QSettings().setValue("appearance/starMapReducedMotion", value);
        m_canvas->setMotionEnabled(!value);
    });
    connect(m_showNotes, &QCheckBox::toggled, this, &StarMapView::notesVisibilityChanged);
    for (auto *button : findChildren<QPushButton *>())
        button->setFocusPolicy(Qt::TabFocus);
    updateLegend();
}
void StarMapView::applyFilter()
{
    std::optional<WorkStage> stage;
    for (auto it = m_stages.cbegin(); it != m_stages.cend(); ++it)
        if (it.value()->isChecked())
            stage = WorkStage(it.key());
    const int found = m_canvas->setFilter(m_search->text(), stage);
    m_matches->setVisible(!m_search->text().trimmed().isEmpty());
    m_matches->setText(m_search->text().trimmed().isEmpty() ? QString()
                       : found ? QStringLiteral("%1 处，回车前往").arg(found) : QStringLiteral("没有找到"));
}
void StarMapView::placeCard()
{
    if (!m_card->isVisible())
        return;
    const int width = std::min(272, m_canvas->width() - 24);
    m_card->setFixedWidth(width);
    m_card->layout()->activate();
    const int needed = m_card->layout()->hasHeightForWidth() ? m_card->layout()->totalHeightForWidth(width)
                                                             : m_card->sizeHint().height();
    m_card->setGeometry(m_canvas->width() - width - 14, 14, width, std::min(needed, m_canvas->height() - 28));
    m_card->raise();
}
void StarMapView::updateLegend()
{
    const auto counts = m_canvas->loaded() ? m_canvas->stageCounts() : QList<int>();
    for (auto it = m_stages.cbegin(); it != m_stages.cend(); ++it)
    {
        const auto stage = WorkStage(it.key());
        it.value()->setIcon(dot(workStageColor(stage)));
        const int count = counts.value(it.key());
        it.value()->setText(stageLabel(stage) + (count ? QStringLiteral(" %1").arg(count) : QString()));
    }
}
void StarMapView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange && m_help)
        updateLegend();
}
void StarMapView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_help->setVisible(width() >= 900);
    QTimer::singleShot(0, this, &StarMapView::placeCard);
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
void StarMapView::setScoped(bool scoped)
{
    m_all->setVisible(scoped);
}
void StarMapView::setCatalog(const QList<FolderRecord> &folders, const QList<NoteSummary> &notes,
                             const QList<ItemRelation> &relations, const QString &scope)
{
    if (!isVisible() || window()->isMinimized())
        return;
    m_canvas->setCatalog(folders, notes, relations, m_showNotes->isChecked());
    const auto total = folders.size() + (m_showNotes->isChecked() ? notes.size() : 0);
    m_summary->setText(QStringLiteral("%1：%2 个分组，%3 篇笔记，%4 条关联%5%6")
                           .arg(scope)
                           .arg(folders.size())
                           .arg(notes.size())
                           .arg(manualEdgeCount())
                           .arg(total > NodeLimit ? QStringLiteral("（仅显示前 800 个，请缩小筛选范围）") : QString())
                           .arg(m_canvas->edgesLimited() ? QStringLiteral("（部分连线隐藏，请缩小范围）") : QString()));
    m_summary->setToolTip(m_summary->text());
    updateLegend();
    applyFilter();
}

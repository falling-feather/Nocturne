#include "SkyPaint.h"
#include "NocturneStyle.h"

#include <QDateTime>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRadialGradient>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace {
using namespace NocturneUi;
using Projection = std::function<std::optional<QPointF>(const Sky::Horizontal&)>;

QColor alpha(QColor color, qreal a)
{
    color.setAlphaF(float(std::clamp(a, 0., 1.)));
    return color;
}

void glow(QPainter& p, QPointF center, qreal radius, const QColor& light, qreal strength)
{
    QRadialGradient g(center, radius);
    g.setColorAt(0, alpha(light, strength));
    g.setColorAt(.35, alpha(light, strength * .32));
    g.setColorAt(1, alpha(light, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(center, radius, radius);
}

void curve(QPainter& p, const Projection& project, int steps, const std::function<Sky::Horizontal(double)>& at)
{
    QPainterPath path;
    bool open = false;
    QPointF last;
    for (int i = 0; i <= steps; ++i) {
        const auto point = project(at(double(i) / steps));
        if (!point || (open && QLineF(last, *point).length() > 90)) { open = false; if (!point) continue; }
        if (open) path.lineTo(*point); else path.moveTo(*point);
        open = true;
        last = *point;
    }
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

// Shared by both projections: galaxy, grid, constellation lines, stars.
void paintSky(QPainter& p, const Projection& project, const QDateTime& moment, const Sky::Observer& place,
              qreal scale, bool names)
{
    const auto& t = theme();
    const bool ink = t.paper.lightness() > 128;
    p.setPen(Qt::NoPen);
    for (int l = 0; l < 360; l += 4) {
        const double drift = 2.6 * std::sin(l * .19);
        const auto point = project(Sky::horizontal(Sky::fromGalactic(l, drift), moment, place));
        if (!point) continue;
        const double core = std::max(0., std::cos(qDegreesToRadians(double(l))));
        glow(p, *point, (30 + 16 * core) * scale, ink ? t.star : t.glow.lighter(150), (ink ? .025 : .075) + .06 * core * (ink ? .3 : 1));
    }

    auto grid = [&](const QColor& color, Qt::PenStyle style = Qt::SolidLine) {
        p.setPen(QPen(color, .7, style));
    };
    // The celestial equator, then the ecliptic on which the moon travels.
    grid(alpha(t.star, .13));
    curve(p, project, 180, [&](double f) { return Sky::horizontal({f * 360, 0}, moment, place); });
    grid(alpha(t.accent, .42), Qt::DashLine);
    curve(p, project, 180, [&](double f) { return Sky::horizontal(Sky::fromEcliptic(f * 360, 0), moment, place); });

    QList<std::optional<QPointF>> seen;
    for (const auto& star : Sky::stars())
        seen.append(project(Sky::horizontal({star.ra, star.dec}, moment, place)));
    p.setPen(QPen(alpha(t.star, ink ? .30 : .24), .8));
    for (const auto& line : Sky::figures())
        if (seen[line.from] && seen[line.to]) p.drawLine(*seen[line.from], *seen[line.to]);
    QFont font(sansFamily());
    font.setPixelSize(11);
    p.setFont(font);
    for (int i = 0; i < seen.size(); ++i) {
        if (!seen[i]) continue;
        const auto& star = Sky::stars()[i];
        const qreal size = std::max(.7, 2.5 - .5 * star.magnitude) * std::min(1.25, .8 + scale * .25);
        if (star.magnitude < 1.4 && !ink) glow(p, *seen[i], size * 4.2, t.star, .30);
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(t.star, std::clamp(1.05 - star.magnitude * .13, .4, 1.)));
        p.drawEllipse(*seen[i], size, size);
        if (names && star.name) {
            p.setPen(alpha(t.muted, .95));
            p.drawText(*seen[i] + QPointF(size + 5, 4), QString::fromUtf8(star.name));
        }
    }
}

struct Noise {
    quint32 state = 7309;
    double operator()() { state = state * 1664525u + 1013904223u; return (state >> 8) / 16777216.; }
};

void renderHorizon(QPainter& p, const QSizeF& size, const Sky::Night& night, const Sky::Observer& place)
{
    const auto& t = theme();
    const bool ink = t.paper.lightness() > 128;
    const qreal w = size.width(), h = size.height();
    const qreal sea = std::floor(h * .74), radius = std::max(w * .52, sea * .86);
    const QPointF south(w * .54, sea);
    p.setRenderHint(QPainter::Antialiasing);

    QLinearGradient sky(0, 0, 0, sea);
    sky.setColorAt(0, alpha(t.glow, 0));
    sky.setColorAt(.45, alpha(t.glow, .30));
    sky.setColorAt(1, alpha(t.glow, .95));
    p.fillRect(QRectF(0, 0, w, sea), sky);

    const bool northern = place.latitude >= 0;
    // Look away from the pole, where the sun, moon and planets pass.
    const Projection project = [=](const Sky::Horizontal& at) -> std::optional<QPointF> {
        if (at.altitude < 0) return std::nullopt;
        const double altitude = qDegreesToRadians(at.altitude);
        const double azimuth = qDegreesToRadians(at.azimuth + (northern ? 180 : 0));
        const double ahead = std::cos(altitude) * std::cos(azimuth);
        if (ahead < -.45) return std::nullopt;
        const double k = radius / (1 + ahead);
        const QPointF point(south.x() + k * std::cos(altitude) * std::sin(azimuth), south.y() - k * std::sin(altitude));
        if (point.y() < 4 || point.x() < -30 || point.x() > w + 30) return std::nullopt;
        return point;
    };
    p.save();
    p.setClipRect(QRectF(0, 0, w, sea));
    p.setPen(QPen(alpha(t.star, .10), .7));
    for (int altitude : {30, 60})
        curve(p, project, 90, [&](double f) { return Sky::Horizontal{double(altitude), 40 + f * 280 + (northern ? 0 : 180)}; });
    paintSky(p, project, night.moment, place, w / 420, false);
    p.restore();

    const auto moon = Sky::moon(night.moment);
    const auto at = Sky::horizontal(moon.position, night.moment, place);
    auto moonPoint = project(at);
    if (moonPoint && moonPoint->y() < h * .16) moonPoint.reset(); // too high for this window
    if (moonPoint) {
        glow(p, *moonPoint, 92, ink ? t.paper : t.star, .16 + .26 * moon.illumination);
        glow(p, *moonPoint, 34, ink ? t.paper : t.star, .30 * moon.illumination);
        paintMoon(p, *moonPoint, 11, moon.elongation, !northern);
    }

    QLinearGradient water(0, sea, 0, h);
    water.setColorAt(0, alpha(t.glow, ink ? .8 : .62));
    water.setColorAt(1, alpha(t.glow, ink ? .35 : .08));
    p.fillRect(QRectF(0, sea, w, h - sea), water);
    Noise random;
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 150; ++i) {
        const qreal depth = random(), y = sea + 4 + (h - sea) * depth;
        p.fillRect(QRectF(random() * w, y, 5 + random() * 26, .7), alpha(t.star, (.05 + .10 * random()) * (1 - .6 * depth)));
    }
    if (moonPoint) {
        for (int i = 0; i < 70; ++i) {
            const qreal depth = random(), y = sea + 1 + (h - sea) * depth;
            const qreal width = 3 + random() * (6 + 12 * depth);
            const qreal x = moonPoint->x() + (random() - .5) * (8 + 46 * depth) - width / 2;
            p.fillRect(QRectF(x, y, width, 1), alpha(ink ? t.paper : t.star, moon.illumination * (.62 - .5 * depth) * random()));
        }
    }

    // Bearing scale along the waterline.
    p.setPen(QPen(alpha(t.star, .42), .8));
    p.drawLine(QPointF(0, sea), QPointF(w, sea));
    QFont font(sansFamily());
    font.setPixelSize(10);
    p.setFont(font);
    for (int bearing = 100; bearing <= 260; bearing += 5) {
        const auto point = project({0, double(northern ? bearing : (bearing + 180) % 360)});
        if (!point) continue;
        const bool major = bearing % 45 == 0;
        p.setPen(QPen(alpha(t.star, major ? .8 : .30), .8));
        p.drawLine(*point, *point + QPointF(0, major ? 6 : 3));
        if (major) {
            p.setPen(alpha(t.muted, .95));
            p.drawText(QRectF(point->x() - 20, sea + 7, 40, 14), Qt::AlignCenter,
                       Sky::directionName(northern ? bearing : bearing + 180));
        }
    }

    // One small boat; its lamp is the only warm light in the scene.
    const QPointF boat(w * .27, sea);
    p.setPen(Qt::NoPen);
    const QColor hull = ink ? t.heading : t.rail.darker(125);
    p.setBrush(hull);
    p.drawPolygon(QPolygonF{boat + QPointF(-9, 0), boat + QPointF(10, 0), boat + QPointF(6, 4.4), boat + QPointF(-6, 4.4)});
    p.fillRect(QRectF(boat.x() - .5, boat.y() - 19, 1.1, 19), hull);
    p.drawPolygon(QPolygonF{boat + QPointF(1.6, -17), boat + QPointF(1.6, -2), boat + QPointF(9, -2)});
    p.setBrush(alpha(hull, .7));
    p.drawPolygon(QPolygonF{boat + QPointF(-1.6, -13), boat + QPointF(-1.6, -2), boat + QPointF(-7, -2)});
    glow(p, boat + QPointF(0, -20), 13, t.accent, .75);
    p.setBrush(t.accent);
    p.drawEllipse(boat + QPointF(0, -20), 1.5, 1.5);
    for (int i = 0; i < 5; ++i)
        p.fillRect(QRectF(boat.x() - 2 + (i % 2), sea + 8 + i * 4.5, 4 - i * .5, 1), alpha(t.accent, .5 - i * .09));

    // The sky melts into the hull above it.
    QLinearGradient fade(0, 0, 0, h * .34);
    fade.setColorAt(0, Qt::transparent);
    fade.setColorAt(1, Qt::black);
    p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    p.fillRect(QRectF(0, 0, w, h * .34), fade);
}
}

namespace NocturneUi {
void paintMoon(QPainter& p, QPointF center, qreal radius, double elongation, bool south)
{
    const auto& t = theme();
    const bool ink = t.paper.lightness() > 128;
    double e = std::fmod(elongation + 360, 360.);
    const bool waning = e > 180;
    if (waning) e = 360 - e;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);
    p.setPen(QPen(alpha(ink ? t.heading : t.star, ink ? .85 : .38), std::max(.7, radius * .06)));
    p.setBrush(ink ? alpha(t.heading, .82) : t.rail);
    p.drawEllipse(QPointF(), radius, radius);
    if (waning != south) p.scale(-1, 1);
    const qreal inner = radius * std::cos(qDegreesToRadians(e));
    QPainterPath lit;
    lit.moveTo(0, -radius);
    lit.arcTo(QRectF(-radius, -radius, 2 * radius, 2 * radius), 90, -180);
    lit.arcTo(QRectF(-std::abs(inner), -radius, 2 * std::abs(inner), 2 * radius), 270, inner >= 0 ? 180 : -180);
    lit.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(ink ? QColor("#FFFFFF") : t.star);
    if (e > 2) p.drawPath(lit);
    if (radius >= 9 && e > 60) {
        // The larger maria, placed as seen from the northern hemisphere.
        p.setClipPath(lit);
        if (waning != south) p.scale(-1, 1);
        if (south) p.rotate(180);
        p.setBrush(alpha(ink ? t.heading : t.rail, .13));
        p.drawEllipse(QPointF(-.30 * radius, -.34 * radius), .34 * radius, .28 * radius);
        p.drawEllipse(QPointF(.26 * radius, -.24 * radius), .22 * radius, .19 * radius);
        p.drawEllipse(QPointF(.40 * radius, .02 * radius), .20 * radius, .22 * radius);
        p.drawEllipse(QPointF(-.48 * radius, .10 * radius), .26 * radius, .36 * radius);
        p.drawEllipse(QPointF(-.16 * radius, .36 * radius), .20 * radius, .14 * radius);
    }
    p.restore();
}

void paintHorizon(QPainter& painter, const QRect& area, int intensity)
{
    if (area.isEmpty() || intensity <= 0) return;
    const auto place = Sky::observer();
    const auto night = Sky::night(QDateTime::currentDateTime(), place);
    const qreal dpr = painter.device()->devicePixelRatioF();
    const auto key = QStringLiteral("nocturne-sky/%1/%2x%3/%4/%5/%6").arg(theme().id + theme().glow.name())
        .arg(area.width()).arg(area.height()).arg(dpr).arg(night.moment.toSecsSinceEpoch() / 300).arg(place.latitude);
    QPixmap scene;
    if (!QPixmapCache::find(key, &scene)) {
        scene = QPixmap(area.size() * dpr);
        scene.setDevicePixelRatio(dpr);
        scene.fill(Qt::transparent);
        QPainter canvas(&scene);
        renderHorizon(canvas, area.size(), night, place);
        canvas.end();
        QPixmapCache::insert(key, scene);
    }
    painter.save();
    painter.setOpacity(painter.opacity() * intensity / 100.);
    painter.drawPixmap(area.topLeft(), scene);
    painter.restore();
}

void paintZenith(QPainter& p, QPointF center, qreal radius, const QDateTime& moment,
                 const Sky::Observer& place, qreal sweep)
{
    const auto& t = theme();
    const bool ink = t.paper.lightness() > 128;
    // Winding the clock back turns the whole sky around the pole.
    const auto when = moment.addSecs(qint64(-sweep * 240));
    const Projection project = [=](const Sky::Horizontal& at) -> std::optional<QPointF> {
        if (at.altitude < 0) return std::nullopt;
        const double r = radius * std::tan(qDegreesToRadians((90 - at.altitude) / 2));
        const double azimuth = qDegreesToRadians(at.azimuth);
        return center + QPointF(-r * std::sin(azimuth), -r * std::cos(azimuth)); // east is left when looking up
    };
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath dome;
    dome.addEllipse(center, radius, radius);
    QRadialGradient sky(center, radius);
    sky.setColorAt(0, alpha(ink ? t.paper : t.glow, ink ? .9 : .10));
    sky.setColorAt(.72, alpha(ink ? t.paper : t.glow, ink ? .65 : .34));
    sky.setColorAt(1, alpha(t.glow, .85));
    p.fillPath(dome, sky);
    p.setClipPath(dome);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(alpha(t.star, .11), .7));
    for (int altitude : {30, 60}) {
        const qreal r = radius * std::tan(qDegreesToRadians((90. - altitude) / 2));
        p.drawEllipse(center, r, r);
    }
    p.drawLine(center - QPointF(0, radius), center + QPointF(0, radius));
    p.drawLine(center - QPointF(radius, 0), center + QPointF(radius, 0));
    paintSky(p, project, when, place, radius / 210, radius > 190);
    const auto moon = Sky::moon(when);
    if (const auto at = project(Sky::horizontal(moon.position, when, place))) {
        const auto light = ink ? t.paper : t.star;
        glow(p, *at, radius * .30, light, .10 + .20 * moon.illumination);
        paintMoon(p, *at, std::max(8., radius * .042), moon.elongation, place.latitude < 0);
    }
    p.restore();
}

void paintMoonMark(QPainter& p, const QRect& area, const QColor& color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(QRectF(area).center());
    const qreal scale = std::min(area.width(), area.height()) / 36.;
    p.scale(scale, scale);
    // Crescent moon as a hull, a mast light above it.
    QPainterPath full, negative;
    full.addEllipse(QRectF(-13, -13, 26, 26));
    negative.addEllipse(QRectF(-9.5, -18.5, 25, 25));
    p.fillPath(full.subtracted(negative), color);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QPointF(4.6, -5.4), 2.1, 2.1);
    p.restore();
}
}

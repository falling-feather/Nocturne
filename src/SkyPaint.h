#pragma once

#include "Sky.h"
#include <QPointF>
#include <QRectF>

class QPainter;
class QColor;

namespace NocturneUi {
// Lit fraction and side follow the real phase; southern observers see it mirrored.
void paintMoon(QPainter& painter, QPointF center, qreal radius, double elongation, bool south = false);
// View toward the south over open water, used below the directory. Cached per size and five minutes.
void paintHorizon(QPainter& painter, const QRect& area, int intensity);
// Whole sky with the zenith in the middle. `sweep` rotates the sky back by degrees.
void paintZenith(QPainter& painter, QPointF center, qreal radius, const QDateTime& moment,
                 const Sky::Observer& place, qreal sweep = 0);
void paintMoonMark(QPainter& painter, const QRect& area, const QColor& color);
}

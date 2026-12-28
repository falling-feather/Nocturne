#pragma once

#include <QString>
#include <QStringList>

class QColor;
class QPainter;
class QRect;

// Presentation state only. Values never flow into saved HTML or source files.
namespace NocturneUi {
struct LayoutProfile {
    QString id;
    int writingWidth;
    int navigationWidth;
    int landscape;
    bool compact;
    bool serif;
    bool directory;
    bool formatting;
};
constexpr int minPage = 640, maxPage = 1200;
constexpr int minSidebar = 244, maxSidebar = 360;
const QStringList& layoutIds();
QString layoutTitle(const QString& id);
LayoutProfile defaultLayout(const QString& id);
LayoutProfile readLayout(QString id = {});
void writeLayout(const LayoutProfile& profile);
const LayoutProfile& profile();
void setProfile(const LayoutProfile& layout);

void paintHorizon(QPainter& painter, const QRect& area, const QColor& sky, int intensity);
void paintOrbits(QPainter& painter, const QRect& area, const QColor& color, int intensity);
void paintMoonMark(QPainter& painter, const QRect& area, const QColor& color);
}

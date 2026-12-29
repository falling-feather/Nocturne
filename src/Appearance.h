#pragma once

#include <QString>
#include <QStringList>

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
void paintLayout(QPainter& painter, const QRect& box, const LayoutProfile& design);
}

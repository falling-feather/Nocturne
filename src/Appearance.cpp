#include "Appearance.h"

#include <QSettings>

namespace NocturneUi {
const QStringList& layoutIds()
{
    static const QStringList ids{"voyage", "reading", "desk"};
    return ids;
}

QString layoutTitle(const QString& id)
{
    if (id == "reading") return QStringLiteral("静读");
    if (id == "desk") return QStringLiteral("工作台");
    return QStringLiteral("夜航");
}

LayoutProfile defaultLayout(const QString& id)
{
    if (id == "reading") return {"reading", 780, 266, 0, false, true, false, false};
    if (id == "desk") return {"desk", 1160, 288, 0, true, false, true, true};
    return {"voyage", 940, 296, 92, false, true, true, true};
}

namespace {
LayoutProfile active = defaultLayout("voyage");
}
const LayoutProfile& profile() { return active; }
void setProfile(const LayoutProfile& layout) { active = layout; }

LayoutProfile readLayout(QString id)
{
    QSettings settings;
    if (id.isEmpty()) id = settings.value("appearance/layout","voyage").toString();
    auto p = defaultLayout(id);
    settings.beginGroup("appearance/layouts/" + p.id);
    auto number = [&](const QString& name, int fallback, int low, int high) {
        bool valid = false;
        const int value = settings.value(name, fallback).toInt(&valid);
        return valid ? qBound(low, value, high) : fallback;
    };
    p.writingWidth = number("writingWidth", p.writingWidth, minPage, maxPage);
    p.navigationWidth = number("navigationWidth", p.navigationWidth, minSidebar, maxSidebar);
    p.landscape = number("landscape", p.landscape, 0, 100);
    p.compact = settings.value("compact", p.compact).toBool();
    p.serif = settings.value("serif", p.serif).toBool();
    p.directory = settings.value("directory", p.directory).toBool();
    p.formatting = settings.value("formatting", p.formatting).toBool();
    return p;
}

void writeLayout(const LayoutProfile& p)
{
    QSettings settings;
    settings.beginGroup("appearance/layouts/" + p.id);
    settings.setValue("writingWidth", p.writingWidth);
    settings.setValue("navigationWidth", p.navigationWidth);
    settings.setValue("landscape", p.landscape);
    settings.setValue("compact", p.compact);
    settings.setValue("serif", p.serif);
    settings.setValue("directory", p.directory);
    settings.setValue("formatting", p.formatting);
}
}

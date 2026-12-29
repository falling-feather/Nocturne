#include "NocturneStyle.h"
#include "Appearance.h"
#include "SkyPaint.h"
#include "WindowChrome.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QFontDatabase>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmapCache>
#include <QStyleOptionViewItem>
#include <QTranslator>
#include <QWidgetAction>
#include <initializer_list>

namespace {
// Translate Qt's standard editing commands for every text/line editor,
// including sticky notes and dialog fields, without changing their behavior.
class EditingTranslator final : public QTranslator
{
public:
    explicit EditingTranslator(QObject* parent) : QTranslator(parent) {}
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* source, const char*, int) const override
    {
        static const QHash<QString, QString> labels = {
            {"undo", QStringLiteral("撤销")}, {"redo", QStringLiteral("重做")},
            {"cut", QStringLiteral("剪切")}, {"copy", QStringLiteral("复制")},
            {"paste", QStringLiteral("粘贴")}, {"delete", QStringLiteral("删除")},
            {"select all", QStringLiteral("全选")},
            {"copy link location", QStringLiteral("复制链接地址")},
            {"copy link address", QStringLiteral("复制链接地址")}
        };
        return labels.value(QString::fromUtf8(source).remove('&').toLower());
    }
};

QString firstInstalledFamily(std::initializer_list<QString> candidates)
{
    const QStringList installed = QFontDatabase::families();
    for (const QString& candidate : candidates)
        if (installed.contains(candidate, Qt::CaseInsensitive))
            return candidate;
    return QStringLiteral("Microsoft YaHei UI");
}

// rail, title and sidebar are one continuous hull; paper is the only lit surface.
// Last row: primary, primaryText, selection, glow, star.
const NocturneUi::Theme builtInThemes[] = {
    { "night", "夜航 · 墨夜月光",
      "#080B12", "#0A0E16", "#0A0E16", "#121823", "#161D2A", "#263043",
      "#D5DCE8", "#8E9BB0", "#F2B45A", "#1A1206", "#1C2535", "#151C29", "#74CFA3", "#F2F5FB",
      "#E4EAF5", "#0B0F18", "#2C3C5A", "#233761", "#DCE8FF" },
    { "harbor", "雾港 · 青灰雾灯",
      "#0A1110", "#0D1514", "#0D1514", "#15201E", "#1A2725", "#2A3A37",
      "#D3DFDB", "#8DA39D", "#8FDCC0", "#08201A", "#20302D", "#182523", "#8FDCC0", "#EDF6F2",
      "#DDEDE7", "#0C1816", "#2B4A44", "#1F4C45", "#D8F3EA" },
    { "moonlight", "月白 · 素纸朱旗",
      "#DDE3EA", "#E2E7ED", "#E2E7ED", "#FCFCFB", "#F4F6F8", "#CBD3DC",
      "#263343", "#566577", "#BC3B28", "#FFFFFF", "#FFFFFF", "#EDF1F5", "#24705A", "#141F2D",
      "#243447", "#FFFFFF", "#C9DAEC", "#B5C6D9", "#2F435C" },
    { "starsea", "星海 · 紫夜冰蓝",
      "#0A0818", "#0D0B1D", "#0D0B1D", "#15132B", "#1B1836", "#2F2B55",
      "#DCDAF2", "#9A96BF", "#7FD8F5", "#061A24", "#242046", "#1A1735", "#7FE0C0", "#F3F1FF",
      "#E0E6FF", "#0E0B22", "#3A3672", "#3C2C80", "#E4E0FF" },
    { "redlamp", "赤灯 · 夜视红光",
      "#090303", "#0C0404", "#0C0404", "#130707", "#190909", "#3B1614",
      "#E56F60", "#B65A4F", "#FF9678", "#1A0504", "#2A0E0D", "#1D0A09", "#E56F60", "#FFA491",
      "#E56F60", "#160404", "#5A1E19", "#4A1210", "#FF947E" }
};
QList<NocturneUi::Theme>& registry()
{
    static QList<NocturneUi::Theme> list(std::begin(builtInThemes), std::end(builtInThemes));
    return list;
}
int currentTheme = 0;

void drawGlyph(QPainter& p, NocturneUi::Glyph glyph)
{
    using G = NocturneUi::Glyph;
    QPainterPath path;
    switch (glyph) {
    case G::Notebook:
        p.drawRoundedRect(QRectF(5, 3, 15, 18), 1.5, 1.5);
        p.drawLine(9, 3, 9, 21);
        for (int y : {7, 12, 17}) p.drawLine(3, y, 6, y);
        p.drawLine(12, 8, 17, 8); p.drawLine(12, 12, 17, 12); break;
    case G::Sticky:
        path.moveTo(20, 11); path.lineTo(20, 4); path.lineTo(4, 4);
        path.lineTo(4, 20); path.lineTo(12, 20); p.drawPath(path);
        p.drawLine(18, 14, 18, 22); p.drawLine(14, 18, 22, 18); break;
    case G::Book:
        path.moveTo(12, 6); path.cubicTo(8, 3, 5, 3, 2, 5);
        path.lineTo(2, 20); path.cubicTo(5, 18, 8, 18, 12, 21);
        path.cubicTo(16, 18, 19, 18, 22, 20); path.lineTo(22, 5);
        path.cubicTo(19, 3, 16, 3, 12, 6); path.lineTo(12, 21);
        p.drawPath(path); break;
    case G::Todo:
        p.drawEllipse(QRectF(3, 3, 18, 18));
        path.moveTo(7, 12); path.lineTo(10.5, 15.5); path.lineTo(17, 9); p.drawPath(path); break;
    case G::Settings: // ship's wheel
        p.drawEllipse(QRectF(5.6, 5.6, 12.8, 12.8));
        p.drawEllipse(QRectF(9.6, 9.6, 4.8, 4.8));
        for (int i = 0; i < 8; ++i) {
            p.save(); p.translate(12, 12); p.rotate(i * 45 + 22.5);
            p.drawLine(QPointF(0, -2.4), QPointF(0, -10)); p.restore();
        }
        break;
    case G::Palette:
        path.moveTo(20, 15); path.cubicTo(24, 6, 17, 1, 10, 3);
        path.cubicTo(0, 5, 1, 20, 10, 21); path.cubicTo(15, 22, 11, 16, 15, 16);
        path.cubicTo(17, 16, 19, 17, 20, 15); p.drawPath(path);
        for (const QPointF& pt : {QPointF(7, 8), QPointF(12, 6), QPointF(17, 8), QPointF(6, 13)})
            p.drawEllipse(pt, 0.8, 0.8);
        break;
    case G::Search:
        p.drawEllipse(QRectF(3, 3, 12, 12)); p.drawLine(14, 14, 21, 21); break;
    case G::Folder:
        path.moveTo(3, 6); path.lineTo(9, 6); path.lineTo(11, 9); path.lineTo(21, 9);
        path.lineTo(21, 20); path.lineTo(3, 20); path.closeSubpath(); p.drawPath(path); break;
    case G::Plus: p.drawLine(12, 5, 12, 19); p.drawLine(5, 12, 19, 12); break;
    case G::Close: p.drawLine(6, 6, 18, 18); p.drawLine(6, 18, 18, 6); break;
    case G::Minimize: p.drawLine(5, 13, 19, 13); break;
    case G::Maximize: p.drawRect(QRectF(5, 5, 14, 14)); break;
    case G::Restore:
        path.moveTo(9, 5); path.lineTo(20, 5); path.lineTo(20, 16); p.drawPath(path);
        p.drawRect(QRectF(5, 9, 11, 11)); break;
    case G::Focus:
        p.drawEllipse(QRectF(3, 3, 18, 18)); p.drawEllipse(QRectF(8, 8, 8, 8)); break;
    case G::Image:
        p.drawRoundedRect(QRectF(3, 3, 18, 18), 1.5, 1.5);
        p.drawEllipse(QPointF(8, 8), 1.5, 1.5);
        path.moveTo(4, 18); path.lineTo(11, 11); path.lineTo(15, 15);
        path.lineTo(18, 12); path.lineTo(21, 15); p.drawPath(path); break;
    case G::Bullet:
    case G::Numbered:
        for (int y : {6, 12, 18}) {
            p.drawLine(10, y, 21, y);
            if (glyph == G::Bullet) p.drawEllipse(QPointF(4.5, y), 0.7, 0.7);
            else { QFont f("Segoe UI"); f.setPixelSize(7); p.setFont(f);
                p.drawText(QRectF(1, y - 4.5, 6, 9), Qt::AlignCenter, QString::number(y / 6)); }
        }
        break;
    case G::Pin:
        path.moveTo(8, 3); path.lineTo(17, 3); path.lineTo(16, 10);
        path.lineTo(20, 14); path.lineTo(5, 14); path.lineTo(9, 10);
        path.closeSubpath(); p.drawPath(path); p.drawLine(12, 14, 12, 22); break;
    case G::More:
        for (int x : {5, 12, 19}) p.drawEllipse(QPointF(x, 12), 0.8, 0.8);
        break;
    case G::Trash:
        p.drawLine(4, 6, 20, 6); p.drawLine(9, 3, 15, 3);
        path.moveTo(6, 6); path.lineTo(7, 21); path.lineTo(17, 21); path.lineTo(18, 6);
        p.drawPath(path); p.drawLine(10, 10, 10, 17); p.drawLine(14, 10, 14, 17); break;
    case G::Chevron:
        path.moveTo(6, 9); path.lineTo(12, 15); path.lineTo(18, 9); p.drawPath(path); break;
    case G::ArrowLeft:
        path.moveTo(14, 5); path.lineTo(7, 12); path.lineTo(14, 19); p.drawPath(path); break;
    case G::ArrowRight:
        path.moveTo(9, 5); path.lineTo(16, 12); path.lineTo(9, 19); p.drawPath(path); break;
    case G::Directory:
        p.drawRoundedRect(QRectF(3,4,18,16),2,2); p.drawLine(9,4,9,20);
        p.drawLine(5,8,7,8); p.drawLine(5,11,7,11); break;
    case G::Outline:
        p.drawLine(4,5,4,19);
        for (int y : {5,12,19}) p.drawLine(y==12?12:9,y,20,y);
        break;
    case G::Format:
        p.drawLine(5,4,19,4); p.drawLine(12,4,12,16); p.drawLine(9,16,15,16);
        p.drawLine(5,4,5,7); p.drawLine(19,4,19,7); p.drawLine(4,20,20,20); break;
    case G::AlignLeft: case G::AlignCenter: case G::AlignRight: {
        const int x = glyph==G::AlignLeft ? 3 : glyph==G::AlignCenter ? 6 : 9;
        for (int y : {5,15}) {
            p.drawLine(3,y,21,y); p.drawLine(x,y+5,x+12,y+5);
        }
        break;
    }
    case G::ImageSize:
        p.drawRoundedRect(QRectF(3,4,18,16),2,2); p.drawLine(8,15,16,9);
        path.moveTo(12,9); path.lineTo(16,9); path.lineTo(16,13);
        path.moveTo(8,11); path.lineTo(8,15); path.lineTo(12,15); p.drawPath(path); break;
    case G::Math:
        path.moveTo(19,7); path.lineTo(19,4); path.lineTo(5,4); path.lineTo(13,12);
        path.lineTo(5,20); path.lineTo(19,20); path.lineTo(19,17); p.drawPath(path); break;
    case G::Tag:
        path.moveTo(3,4); path.lineTo(12,4); path.lineTo(21,13); path.lineTo(13,21);
        path.lineTo(3,12); path.closeSubpath(); p.drawPath(path);
        p.drawEllipse(QPointF(8,9),1.5,1.5); break;
    case G::Filter:
        p.drawLine(3, 6, 11, 6); p.drawLine(17, 6, 21, 6);
        p.drawEllipse(QPointF(14, 6), 2.6, 2.6);
        p.drawLine(3, 17, 6, 17); p.drawLine(12, 17, 21, 17);
        p.drawEllipse(QPointF(9, 17), 2.6, 2.6); break;
    case G::Refresh:
        p.drawArc(QRectF(4,4,16,16), 45 * 16, 296 * 16);
        path.moveTo(18, 3); path.lineTo(18, 8); path.lineTo(13, 8); p.drawPath(path); break;
    case G::Constellation:
        p.drawLine(6, 15, 11, 8); p.drawLine(14, 9, 17, 13);
        p.drawLine(7, 17, 16, 16);
        for (const auto& point : {QPointF(5, 17), QPointF(12, 6), QPointF(19, 15)})
            p.drawEllipse(point, 2.3, 2.3);
        break;
    case G::Memory: // compass
        p.drawEllipse(QRectF(3, 3, 18, 18));
        path.moveTo(16, 8); path.lineTo(13.4, 13.4); path.lineTo(8, 16); path.lineTo(10.6, 10.6); path.closeSubpath();
        p.drawPath(path); break;
    case G::Moon:
        path.moveTo(19.5, 14.4); path.cubicTo(13, 17, 7, 11, 9.6, 4.5);
        path.cubicTo(1.5, 7.5, 2.5, 20.5, 12, 20.5); path.cubicTo(15.6, 20.5, 18.4, 18, 19.5, 14.4);
        p.drawPath(path); break;
    case G::Command:
        path.moveTo(5, 7); path.lineTo(10, 12); path.lineTo(5, 17); p.drawPath(path);
        p.drawLine(13, 17, 19, 17); break;
    case G::Import: case G::Export:
        path.moveTo(4, 14); path.lineTo(4, 20); path.lineTo(20, 20); path.lineTo(20, 14);
        path.moveTo(12, 3.5); path.lineTo(12, 15);
        if (glyph == G::Import) { path.moveTo(7.5, 10.5); path.lineTo(12, 15); path.lineTo(16.5, 10.5); }
        else { path.moveTo(7.5, 8); path.lineTo(12, 3.5); path.lineTo(16.5, 8); }
        p.drawPath(path); break;
    case G::Archive:
        p.drawRoundedRect(QRectF(3, 4, 18, 5), 1.2, 1.2);
        path.moveTo(5, 9); path.lineTo(5, 20); path.lineTo(19, 20); path.lineTo(19, 9); p.drawPath(path);
        p.drawLine(9.5, 13, 14.5, 13); break;
    case G::Drive:
        p.drawEllipse(QRectF(4, 3, 16, 5));
        path.moveTo(4, 5.5); path.lineTo(4, 18.5); path.cubicTo(4, 22, 20, 22, 20, 18.5); path.lineTo(20, 5.5);
        path.moveTo(4, 12); path.cubicTo(4, 15.4, 20, 15.4, 20, 12); p.drawPath(path); break;
    case G::Key:
        p.drawRoundedRect(QRectF(2.5, 6, 19, 12), 2, 2);
        for (int x : {6, 10, 14, 18}) p.drawPoint(QPointF(x, 10));
        p.drawLine(8, 14, 16, 14); break;
    case G::History:
        p.drawArc(QRectF(3.5, 3.5, 17, 17), 150 * 16, 320 * 16);
        path.moveTo(3.5, 4.5); path.lineTo(4.2, 8.6); path.lineTo(8.3, 8);
        path.moveTo(12, 7.5); path.lineTo(12, 12.4); path.lineTo(15.4, 14.4); p.drawPath(path); break;
    case G::Rename:
        path.moveTo(4, 20); path.lineTo(5, 15.5); path.lineTo(16, 4.5); path.lineTo(19.5, 8);
        path.lineTo(8.5, 19); path.closeSubpath(); p.drawPath(path); p.drawLine(13.5, 7, 17, 10.5); break;
    case G::Link:
        p.save(); p.translate(12, 12); p.rotate(-45);
        path.moveTo(-1, -3.4); path.lineTo(-6, -3.4); path.arcTo(QRectF(-9.4, -3.4, 6.8, 6.8), 90, 180); path.lineTo(-1, 3.4);
        path.moveTo(1, -3.4); path.lineTo(6, -3.4); path.arcTo(QRectF(2.6, -3.4, 6.8, 6.8), 90, -180); path.lineTo(1, 3.4);
        p.drawPath(path); p.drawLine(QPointF(-3.5, 0), QPointF(3.5, 0)); p.restore(); break;
    case G::Mic:
        p.drawRoundedRect(QRectF(9, 3, 6, 11), 3, 3);
        path.moveTo(5.5, 11); path.cubicTo(5.5, 19.5, 18.5, 19.5, 18.5, 11); p.drawPath(path);
        p.drawLine(QPointF(12, 17.4), QPointF(12, 21)); break;
    case G::Table:
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1.5, 1.5);
        p.drawLine(3, 9, 21, 9); p.drawLine(3, 14.5, 21, 14.5); p.drawLine(10, 9, 10, 20); break;
    case G::Template:
        p.drawRoundedRect(QRectF(3, 3, 18, 18), 1.5, 1.5);
        p.drawLine(3, 9, 21, 9); p.drawLine(10, 9, 10, 21); break;
    case G::Power:
        p.drawArc(QRectF(4, 5, 16, 16), 122 * 16, 296 * 16); p.drawLine(12, 3, 12, 11); break;
    case G::Info:
        p.drawEllipse(QRectF(3, 3, 18, 18)); p.drawLine(QPointF(12, 11), QPointF(12, 16.5));
        p.drawEllipse(QPointF(12, 7.7), .4, .4); break;
    case G::Eye:
        path.moveTo(2, 12); path.cubicTo(6, 4.5, 18, 4.5, 22, 12); path.cubicTo(18, 19.5, 6, 19.5, 2, 12);
        p.drawPath(path); p.drawEllipse(QPointF(12, 12), 3, 3); break;
    case G::Copy:
        p.drawRoundedRect(QRectF(8, 8, 12, 13), 1.5, 1.5);
        path.moveTo(16, 4); path.lineTo(4, 4); path.lineTo(4, 17); p.drawPath(path); break;
    case G::Cut:
        p.drawEllipse(QPointF(6.5, 18), 2.8, 2.8); p.drawEllipse(QPointF(17.5, 18), 2.8, 2.8);
        p.drawLine(QPointF(8, 15.6), QPointF(16.5, 3)); p.drawLine(QPointF(16, 15.6), QPointF(7.5, 3)); break;
    case G::Paste:
        p.drawRoundedRect(QRectF(5, 5, 14, 16), 1.5, 1.5); p.drawRoundedRect(QRectF(9, 3, 6, 4), 1, 1);
        p.drawLine(9, 12, 15, 12); p.drawLine(9, 16, 13, 16); break;
    case G::Undo: case G::Redo:
        p.save();
        if (glyph == G::Redo) { p.translate(24, 0); p.scale(-1, 1); }
        path.moveTo(8, 4.5); path.lineTo(3.5, 9); path.lineTo(8, 13.5);
        path.moveTo(3.5, 9); path.lineTo(14, 9); path.cubicTo(22, 9, 22, 20, 14, 20); path.lineTo(9, 20);
        p.drawPath(path); p.restore(); break;
    case G::Locate:
        p.drawEllipse(QRectF(6, 6, 12, 12)); p.drawEllipse(QPointF(12, 12), 1, 1);
        p.drawLine(12, 2, 12, 6); p.drawLine(12, 18, 12, 22); p.drawLine(2, 12, 6, 12); p.drawLine(18, 12, 22, 12); break;
    case G::Desktop:
        p.drawRoundedRect(QRectF(2.5, 4, 19, 12.5), 1.5, 1.5);
        p.drawLine(QPointF(12, 16.5), QPointF(12, 20)); p.drawLine(8, 20, 16, 20); break;
    case G::Tablet:
        p.drawRoundedRect(QRectF(5, 3, 14, 18), 1.8, 1.8); p.drawLine(QPointF(10.5, 18), QPointF(13.5, 18)); break;
    case G::Phone:
        p.drawRoundedRect(QRectF(7.5, 2.5, 9, 19), 1.8, 1.8); p.drawLine(QPointF(11, 18.6), QPointF(13, 18.6)); break;
    case G::Camera:
        path.moveTo(3, 7.5); path.lineTo(7.5, 7.5); path.lineTo(9, 4.5); path.lineTo(15, 4.5); path.lineTo(16.5, 7.5);
        path.lineTo(21, 7.5); path.lineTo(21, 19.5); path.lineTo(3, 19.5); path.closeSubpath(); p.drawPath(path);
        p.drawEllipse(QPointF(12, 13), 3.6, 3.6); break;
    case G::Code:
        path.moveTo(8, 6); path.lineTo(2.5, 12); path.lineTo(8, 18); path.moveTo(16, 6); path.lineTo(21.5, 12); path.lineTo(16, 18);
        p.drawPath(path); p.drawLine(QPointF(13.6, 4.5), QPointF(10.4, 19.5)); break;
    case G::Play:
        path.moveTo(7, 4.5); path.lineTo(19, 12); path.lineTo(7, 19.5); path.closeSubpath(); p.drawPath(path); break;
    case G::Stop: p.drawRoundedRect(QRectF(6, 6, 12, 12), 1.5, 1.5); break;
    }
}
}

namespace NocturneUi {
const Theme& theme() { return registry().at(currentTheme); }
QList<Theme> availableThemes() { return registry(); }

void setTheme(const QString& id)
{
    currentTheme = 0;
    for (int i = 0; i < registry().size(); ++i)
        if (registry().at(i).id == id) currentTheme = i;
}

void setCustomThemes(const QList<Theme>& themes)
{
    const QString active = theme().id;
    registry().resize(std::size(builtInThemes));
    registry().append(themes);
    setTheme(active);
}

QColor sceneColor(const QColor& color)
{
    // Red-light mode keeps every signal within red, including semantic colours.
    if (theme().id != "redlamp") return color;
    const int light = qGray(color.rgb());
    return QColor(qBound(0, 40 + light * 225 / 255, 255), light * 128 / 255, light * 108 / 255, color.alpha());
}

QString instrumentFamily()
{
    static const QString family = firstInstalledFamily({
        QStringLiteral("Bahnschrift"), QStringLiteral("DIN Alternate"), QStringLiteral("Segoe UI")});
    return family;
}

QString serifFamily()
{
    static const QString family = firstInstalledFamily({
        QStringLiteral("Noto Serif SC"), QStringLiteral("Source Han Serif SC"), QStringLiteral("Noto Serif CJK SC"),
        QStringLiteral("FZShuSong-Z01S"), QStringLiteral("STZhongsong"), QStringLiteral("SimSun")});
    return family;
}

QString sansFamily()
{
    static const QString family = firstInstalledFamily({
        QStringLiteral("Noto Sans SC"), QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Source Han Sans SC"),
        QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Microsoft YaHei")});
    return family;
}

// Defer rasterization until Qt asks for a real control size and screen
// scale. A folder list can share one pixmap instead of 18 per entry.
class GlyphEngine final : public QIconEngine
{
public:
    GlyphEngine(Glyph glyph, QColor tone) : m_glyph(glyph), m_tone(tone) {}
    QIconEngine* clone() const override { return new GlyphEngine(m_glyph, m_tone); }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        const qreal side = qMin(rect.width(), rect.height());
        if (side <= 0) return;
        painter->save();
        painter->translate(rect.x() + (rect.width() - side) * 0.5, rect.y() + (rect.height() - side) * 0.5);
        painter->scale(side / 24.0, side / 24.0);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(ink(mode, state), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        drawGlyph(*painter, m_glyph);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const auto key = QStringLiteral("nocturne/%1/%2/%3/%4/%5")
            .arg(int(m_glyph)).arg(ink(mode, state).rgba()).arg(size.width()).arg(size.height()).arg(scale);
        QPixmap image;
        if (QPixmapCache::find(key, &image)) return image;
        image = QPixmap(size * scale);
        image.setDevicePixelRatio(scale);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        paint(&painter, QRect(QPoint(), size), mode, state);
        painter.end();
        QPixmapCache::insert(key, image);
        return image;
    }

private:
    QColor ink(QIcon::Mode mode, QIcon::State state) const
    {
        QColor color = m_tone.isValid() ? m_tone : state == QIcon::On ? theme().heading
            : mode == QIcon::Active ? theme().text : theme().muted;
        if (mode == QIcon::Disabled) color.setAlpha(95);
        return color;
    }
    Glyph m_glyph;
    QColor m_tone;
};

QIcon icon(Glyph glyph, const QColor& color)
{
    return QIcon(new GlyphEngine(glyph, color));
}

void setGlyph(QObject* object, Glyph glyph)
{
    object->setProperty("glyph", static_cast<int>(glyph));
    const QColor color = object->property("iconTone").toString() == QStringLiteral("primary")
        ? theme().primaryText
        : QColor();
    if (auto* button = qobject_cast<QAbstractButton*>(object)) {
        button->setIcon(icon(glyph, color));
        const int size = object->property("iconTone").toString() == "rail" ? 22 :
            glyph == Glyph::Tag || glyph == Glyph::ArrowLeft || glyph == Glyph::ArrowRight ? 16 : 19;
        button->setIconSize(QSize(size, size));
    } else if (auto* action = qobject_cast<QAction*>(object)) {
        action->setIcon(icon(glyph, color));
    }
}

void refreshIcons(QWidget* root)
{
    for (QObject* object : root->findChildren<QObject*>())
        if (object->property("glyph").isValid())
            setGlyph(object, static_cast<Glyph>(object->property("glyph").toInt()));
}

void menuCaption(QMenu* menu, const QString& text)
{
    auto* label = new QLabel(text, menu);
    label->setObjectName(QStringLiteral("menuCaption"));
    auto* caption = new QWidgetAction(menu);
    caption->setDefaultWidget(label);
    caption->setEnabled(false);
    menu->addAction(caption);
}

void dressMenu(QMenu* menu)
{
    using G = Glyph;
    // Matched from the start of the label, longest wording first where two overlap.
    static const QList<QPair<QString, G>> vocabulary = {
        {"新建桌面便签", G::Sticky}, {"新建笔记", G::Plus}, {"新建", G::Folder}, {"导入", G::Import}, {"导出", G::Export},
        {"立即备份", G::Archive}, {"打开备份目录", G::Folder}, {"打开当前资料目录", G::Folder}, {"存储空间", G::Drive},
        {"资料目录与迁移", G::Directory}, {"重命名", G::Rename}, {"移到回收站", G::Trash}, {"删除", G::Trash},
        {"恢复中心", G::Refresh}, {"退出", G::Power}, {"航迹", G::History}, {"选段生成便签", G::Sticky},
        {"查找", G::Search}, {"替换", G::Search}, {"语音", G::Mic}, {"图片", G::Image}, {"表格", G::Table}, {"插入表格", G::Table},
        {"选区转为表格", G::Table}, {"LaTeX", G::Math}, {"转换", G::Math}, {"选区作为 LaTeX", G::Math}, {"编辑公式", G::Math},
        {"插入公式", G::Math}, {"今夜", G::Moon}, {"网页资料库", G::Image}, {"AI 资料库", G::Memory}, {"AI 交接", G::Link},
        {"笔记模板", G::Template}, {"刷新外部", G::Refresh}, {"查看最近刷新", G::Eye}, {"收舟入册", G::Book},
        {"唤笺快捷键", G::Key}, {"航令", G::Command}, {"快捷键", G::Key}, {"备份与恢复", G::Info}, {"移动", G::ArrowRight},
        {"属性与分类", G::Tag}, {"关联资料", G::Link}, {"管理 AI", G::Memory}, {"设为 AI", G::Memory}, {"重新关联", G::Locate},
        {"保存目录副本", G::Archive}, {"取消此刷新", G::Refresh}, {"设置为刷新", G::Refresh}, {"置顶", G::Pin}, {"取消置顶", G::Pin},
        {"在桌面打开", G::Desktop}, {"打开夜航", G::Moon}, {"打开", G::Eye}, {"聚焦", G::Locate}, {"查看", G::Eye}, {"标记完成", G::Todo},
        {"恢复为待办", G::Undo}, {"定位正文", G::Locate}, {"设置待办", G::Todo}, {"取消这段待办", G::Close}, {"分级标题", G::Format},
        {"段落对齐", G::AlignLeft}, {"编辑图片描述", G::Rename}, {"撤销", G::Undo}, {"重做", G::Redo}, {"剪切", G::Cut}, {"复制", G::Copy},
        {"粘贴", G::Paste}, {"专注写作", G::Focus}, {"自定义外观", G::Palette}, {"只看", G::Filter}
    };
    static const QHash<QString, G> standard = {{"edit-undo", G::Undo}, {"edit-redo", G::Redo}, {"edit-cut", G::Cut},
        {"edit-copy", G::Copy}, {"edit-paste", G::Paste}, {"edit-delete", G::Trash}};
    for (auto* action : menu->actions()) {
        if (auto* child = action->menu()) dressMenu(child);
        if (action->isSeparator() || action->isCheckable() || action->property("glyph").isValid()) continue;
        if (const auto known = standard.constFind(action->objectName()); known != standard.cend()) {
            setGlyph(action, *known);
            continue;
        }
        for (const auto& word : vocabulary)
            if (action->text().startsWith(word.first)) { setGlyph(action, word.second); break; }
    }
}

namespace {
// Menus and drop-down lists are separate native windows; give them the hull's corners.
class PopupCorners final : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Show && object->isWidgetType()
            && (qobject_cast<QMenu*>(object) || object->inherits("QComboBoxPrivateContainer")))
            WindowChrome::roundCorners(static_cast<QWidget*>(object));
        return false;
    }
};
}

void applyPalette()
{
    static auto* corners = new PopupCorners(qApp);
    static const bool watching = (qApp->installEventFilter(corners), true);
    Q_UNUSED(watching)
    static auto* editingTranslator = new EditingTranslator(qApp);
    static const bool installed = qApp->installTranslator(editingTranslator);
    Q_UNUSED(installed)
    const auto& t = theme();
    QPalette p;
    p.setColor(QPalette::Window, t.panel);
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.paper);
    p.setColor(QPalette::AlternateBase, t.sidebar);
    p.setColor(QPalette::Text, t.text);
    p.setColor(QPalette::PlaceholderText, t.muted);
    p.setColor(QPalette::Button, t.selected);
    p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::Highlight, t.selection);
    p.setColor(QPalette::HighlightedText, t.text);
    p.setColor(QPalette::Link, t.accent);
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, t.muted);
    qApp->setPalette(p);
}

QString styleSheet()
{
    QString css = QStringLiteral(R"(
        QWidget { font-family: "@sans"; color: @text;
                  selection-background-color: @selection; selection-color: @heading; }
        QMainWindow { background: @rail; }

        /* Hull: one surface shared by title bar, rail, directory and tasks. */
        QFrame#appTitleBar, QFrame#toolRail, QFrame#navigation, QFrame#styleNavigation,
        QFrame#todoPane, QWidget#logoCell, QWidget#workspaceStack, QWidget#notesWorkspace,
        QWidget#styleLibraryWorkspace, QFrame#workspaceContent { background: transparent; border: 0; }

        /* Sheet: the lit page. */
        QFrame#editorPane, QFrame#styleLibraryBody { background: transparent; border: 0; }
        QWidget#writingColumn, QFrame#editorFooter { background: transparent; border: 0; }
        QFrame#documentHeader { background: transparent; border: 0; }
        QFrame#formatBar { @toolbar }
        QFrame#formatBar QToolButton { padding: 0; border-radius: 7px; color: @text; }
        QFrame#formatBar QToolButton:hover { background: @hover; }
        QFrame#formatBar QToolButton:checked { background: @selected; color: @heading; }
        QToolButton#boldButton { font: bold 15px "Segoe UI"; }
        QToolButton#italicButton { font: italic 17px "Georgia"; }
        QToolButton#underlineButton { font: 15px "Segoe UI"; text-decoration: underline; }
        QToolButton#formulaButton { font: 16px "Cambria Math"; }
        QToolButton#colorButton { border-bottom: 2px solid @accent; border-radius: 0; }

        QLabel { background: transparent; border: 0; }
        QLabel#titleBrandName { color: @heading; font-family: "@serif"; font-size: 21px; font-weight: 600; }
        QToolButton#homeButton { border-radius: 9px; padding: 0; }
        QToolButton#appearanceButton, QToolButton#skyButton { padding: 5px 9px; color: @muted; font-size: 12px; border-radius: 8px; }
        QToolButton#appearanceButton:hover, QToolButton#skyButton:hover { background: @hover; color: @heading; }
        QToolButton#skyButton:checked { background: @selected; color: @heading; }
        QToolButton#commandField { background: @hover; color: @muted; border: 1px solid transparent;
            border-radius: 9px; padding: 0; }
        QToolButton#commandField:hover { background: @selected; border-color: @border; color: @text; }
        QLabel#searchHint, QLabel#commandHint { color: @muted; font-family: "@instrument"; font-size: 11px; }

        QLabel#sectionCaption, QLabel#panelTitle { font-family: "@serif"; font-size: 20px; color: @heading; font-weight: 600; }
        QLabel#libraryCount { color: @muted; font: 14px "@instrument"; padding: 4px 0 0 0; }
        QLabel#mutedLabel, QLabel#noteCount, QLabel#todoSummary, QLabel#emptyHint { color: @muted; font-size: 12px; }
        QLabel#noteMeta { color: @muted; font-size: 13px; }
        QLabel#wordCount { color: @muted; font-family: "@instrument", "@sans"; font-size: 12px; }
        QLabel#saveState, QLabel#saveHint { color: @success; font-size: 12px; }
        QLabel#storageLocation, QLabel#spaceHint { color: @muted; font-size: 12px; }
        QLabel#storageOperationStatus { color: @accent; font-size: 12px; }
        QLabel#emptyHeading { color: @heading; font-size: 26px; font-family: "@serif"; }
        QFrame#separator, QFrame#toolSeparator { background: @border; border: 0; }
        QToolButton#footerFocusButton { font-size: 12px; padding: 1px 6px; color: @muted; }

        /* Fields */
        QLineEdit, QKeySequenceEdit { background: @paper; color: @text;
            border: 1px solid @border; border-radius: 8px; padding: 7px 10px; font-size: 13px; }
        QLineEdit:focus, QKeySequenceEdit:focus { border-color: @muted; }
        QLineEdit:disabled { color: @muted; background: @sidebar; }
        QLineEdit#titleEdit { background: transparent; color: @heading; border: 0;
            padding: 0; font-family: "@display"; font-size: @typeSize; font-weight: 600; }
        QLineEdit#searchEdit, QLineEdit#todoInput, QLineEdit#styleProjectSearch { background: @hover; border: 1px solid transparent;
            padding: 6px 7px; border-radius: 9px; }
        QLineEdit#searchEdit:focus, QLineEdit#todoInput:focus, QLineEdit#styleProjectSearch:focus { background: @paper; border-color: @muted; }
        QPlainTextEdit, QTableView { background: @paper; border: 1px solid @border; gridline-color: @border; }
        QPlainTextEdit#sourceEditor { border: 0; font-family: "Consolas"; font-size: 12pt; }
        QTextEdit { background: @paper; color: @text; border: 0; font-size: 12pt; }
        QTextEdit#noteEditor { padding: 0; }

        /* Buttons: one bright primary, everything else stays quiet. */
        QPushButton { background: @selected; color: @text; border: 1px solid @border;
            border-radius: 8px; padding: 7px 13px; font-size: 13px; }
        QPushButton:hover { background: @hover; border-color: @muted; color: @heading; }
        QPushButton:pressed { background: @border; }
        QPushButton:focus, QToolButton:focus { border: 1px solid @accent; }
        QPushButton:disabled { color: @muted; background: @sidebar; }
        QPushButton#primaryButton, QPushButton#roundButton, QPushButton#emptyCreateButton,
        QPushButton[primaryAction="true"], QPushButton#hotkeyApplyButton, QPushButton#collectStickiesAccept {
            color: @primaryText; background: @primary; border: 1px solid @primary; font-weight: 600; }
        QPushButton#primaryButton:hover, QPushButton#roundButton:hover, QPushButton#emptyCreateButton:hover,
        QPushButton[primaryAction="true"]:hover, QPushButton#hotkeyApplyButton:hover, QPushButton#collectStickiesAccept:hover {
            background: @primaryHover; border-color: @primaryHover; color: @primaryText; }
        QPushButton#primaryButton:focus, QPushButton#roundButton:focus, QPushButton[primaryAction="true"]:focus { border: 1px solid @accent; }
        QPushButton[primaryAction="true"], QPushButton#hotkeyApplyButton, QPushButton#collectStickiesAccept { padding: 8px 18px; }
        QPushButton[primaryAction="true"]:disabled { background: @selected; color: @muted; border-color: @border; }
        QPushButton#primaryButton { padding: 3px 8px; font-size: 13px; border-radius: 9px; }
        QPushButton#roundButton { padding: 0; border-radius: 9px; }
        QPushButton#quietButton { border: 1px solid transparent; background: transparent; color: @muted; text-align: left; }
        QPushButton#quietButton:hover { color: @heading; background: @hover; }
        QPushButton#webLibrarySidebarButton, QToolButton#starMapButton {
            background: transparent; color: @muted; border: 1px solid transparent;
            border-radius: 8px; padding: 4px; font-size: 12px; }
        QPushButton#webLibrarySidebarButton:hover, QToolButton#starMapButton:hover { background: @hover; color: @heading; }
        QToolButton#starMapButton:checked { background: @selected; color: @heading; }

        QToolButton { background: transparent; color: @muted; border: 1px solid transparent;
            border-radius: 7px; padding: 3px; font-size: 13px; }
        QToolButton:hover { background: @hover; color: @heading; }
        QToolButton:checked { background: @selected; color: @heading; }
        QToolButton[noteView="true"] { font-size: 13px; border: 1px solid transparent; border-radius: 8px;
            min-height: 22px; padding: 2px 6px; }
        QToolButton[noteView="true"]:checked { color: @heading; background: @selected; }
        QToolButton#catalogFilterToggle { font-size: 12px; min-height: 22px; padding: 2px 6px; border-radius: 8px; }
        QFrame#documentHeader QToolButton { padding: 5px 7px; border-radius: 8px; font-size: 12px; }
        QFrame#documentHeader QToolButton:checked { color: @heading; }
        QToolButton#itemMetadataButton { color: @muted; font-size: 12px; padding: 2px 6px; }
        QToolButton#itemMetadataButton:hover { color: @heading; background: @hover; }
        QToolButton[railButton="true"], QPushButton#secondaryButton {
            background: transparent; border: 1px solid transparent; border-radius: 10px; padding: 0; }
        QToolButton[railButton="true"]:hover, QPushButton#secondaryButton:hover { background: @hover; }
        QToolButton[railButton="true"]:checked { background: @selected; border-color: transparent; }
        QToolButton#themeButton, QToolButton#settingsButton { background: @veil; }
        QToolButton[railButton="true"]:focus, QPushButton#secondaryButton:focus { border-color: @accent; }
        QToolButton::menu-indicator, QPushButton::menu-indicator { image: none; width: 0; height: 0; }
        QToolButton[windowControl="true"] { border: 0; border-radius: 0; }
        QToolButton#windowCloseButton:hover, QToolButton#stickyCloseButton:hover { background: #B4434B; color: #FFFFFF; }

        QComboBox { background: transparent; color: @text; border: 1px solid transparent;
            border-radius: 8px; padding: 5px 8px; font-size: 13px; min-height: 22px; }
        QComboBox:hover { background: @hover; }
        QComboBox:focus { border-color: @muted; }
        QComboBox::drop-down { border: 0; width: 22px; }
        QComboBox#fontSizeCombo { min-height: 20px; padding: 2px 5px; }
        QComboBox#fontSizeCombo QLineEdit { padding: 0; border: 0;
            background: transparent; font-family: "@instrument"; font-size: 13px; }
        QComboBox QAbstractItemView { background: @panel; color: @text;
            border: 1px solid @border; selection-background-color: @selection; selection-color: @heading;
            outline: none; padding: 4px; }
        QComboBox QAbstractItemView::item { min-height: 30px; padding: 3px 8px; }

        /* Menus and tips */
        QMenuBar { background: transparent; color: @muted; padding: 0; spacing: 1px; font-size: 13px; }
        QMenuBar::item { background: transparent; color: @muted; padding: 7px 9px; border-radius: 7px; }
        QMenuBar::item:selected, QMenuBar::item:pressed { background: @hover; color: @heading; }
        QMenu { background: @panel; color: @text; border: 0; padding: 7px; font-size: 13px; }
        QMenu::item { padding: 8px 26px 8px 10px; background: transparent; color: @text; border-radius: 7px; }
        QMenu::icon { padding-left: 10px; }
        QMenu::item:selected { color: @heading; background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
            stop:0 @selection, stop:.55 @selected, stop:1 @panel); }
        QMenu::item:disabled { color: @muted; background: transparent; }
        QMenu::separator { height: 1px; margin: 6px 10px 6px 42px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
            stop:0 @border, stop:1 @panel); }
        QLabel#menuCaption { color: @muted; font-family: "@serif"; font-size: 13px; padding: 9px 12px 4px 11px; background: transparent; }
        QFrame#quickPanel { background: @panel; border: 0; }
        QToolButton#quickSide { border-radius: 8px; padding: 0; }
        QToolButton#quickLink { color: @muted; font-size: 12px; padding: 5px 9px; border-radius: 7px; }
        QToolButton#quickLink:hover { color: @heading; }
        QToolTip { background: @panel; color: @text; border: 1px solid @border; padding: 6px 9px; }

        /* Lists */
        QListWidget { background: transparent; color: @text; border: 0; outline: none; }
        QListWidget#noteList::item, QListWidget#todoList::item { padding: 0; border: 0; background: transparent; }
        QTreeView, QListView { background: @paper; color: @text; border: 1px solid @border; border-radius: 8px;
            selection-background-color: @selection; selection-color: @heading; outline: none; }
        QTreeView::item { min-height: 26px; }
        QListWidget#noteList, QListWidget#todoList { background: transparent; border: 0; }
        QTreeWidget#noteList { background: transparent; border: 0; outline: none; }
        QHeaderView::section { background: @panel; color: @muted; border: 0;
            border-bottom: 1px solid @border; padding: 7px 6px; font-size: 12px; }
        QHeaderView { background: @panel; border: 0; }
        QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }
        QScrollBar::handle:vertical { background: @border; min-height: 28px; border-radius: 2px; }
        QScrollBar::handle:vertical:hover { background: @muted; }
        QScrollBar:horizontal { background: transparent; height: 8px; margin: 2px; }
        QScrollBar::handle:horizontal { background: @border; min-width: 28px; border-radius: 2px; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

        /* Outline */
        QFrame#documentOutline { background: transparent; border: 0; border-left: 1px solid @border; }
        QTreeWidget#headingTree { background: transparent; border: 0; }
        QTreeWidget#headingTree::item { color: @muted; border-radius: 6px; padding-left: 4px; }
        QTreeWidget#headingTree::item:hover { background: @hover; color: @heading; }
        QTreeWidget#headingTree::item:selected { background: @selected; color: @heading; }

        /* Dialogs */
        QDialog, QMessageBox { background: @panel; color: @text; }
        QDialog[nocturneDialog="true"] { border: 1px solid @border; }
        QFrame#dialogHeader { background: @panel; border: 0; }
        QWidget#dialogBody, QWidget#designContents, QScrollArea#designScroll { background: @panel; border: 0; }
        QLabel#dialogCaption { color: @muted; font-size: 13px; }
        QLabel#dialogHeading { color: @heading; font-family: "@serif"; font-size: 25px; font-weight: 600; }
        QLabel#dialogMessage { color: @muted; font-size: 13px; }
        QLabel#designHeading { color: @heading; font-family: "@serif"; font-size: 17px; font-weight: 600; }
        QLabel#designValue { color: @text; font: 14px "@instrument"; }
        QPushButton#resetDesign, QPushButton[textAction="true"] { background: transparent; color: @muted; border: 1px solid transparent; padding: 6px 1px; }
        QWidget#styleLibraryBody QPushButton[textAction="true"] { padding: 6px 9px; }
        QWidget#styleLibraryBody QPushButton[textAction="true"]:hover { background: @hover; }
        QPushButton#resetDesign:hover, QPushButton[textAction="true"]:hover { color: @heading; }
        QLabel#collectHeading, QLabel#hotkeyHeading { color: @heading; font-family: "@serif"; }
        QLabel#collectHint, QLabel#hotkeyHint, QLabel#hotkeyValidationLabel { color: @muted; font-size: 12px; }
        QLabel#collectFormLabel, QLabel#hotkeyFormLabel { color: @text; }
        QListWidget#collectStickyList { background: @paper; border: 1px solid @border; border-radius: 8px; }
        QListWidget#collectStickyList::item { color: @text; padding: 10px; border-bottom: 1px solid @border; }
        QListWidget#collectStickyList::item:selected { background: @selection; }
        QDialog QTextEdit, QPlainTextEdit#voiceTranscript, QPlainTextEdit#formulaSource { border: 1px solid @border; border-radius: 9px; padding: 10px 12px; }
        QDialog QListWidget::item { padding: 8px 10px; border-radius: 7px; }
        QDialog QListWidget::item:selected { background: @selection; color: @heading; }
        QDialog QListWidget { padding: 4px; }
        QDialog QTreeWidget::item { padding: 7px 4px; }
        QDialog QComboBox { background: @paper; border: 1px solid @border; }
        QDialog QComboBox:focus { border-color: @muted; }
        QAbstractSpinBox { background: @paper; color: @text; border: 1px solid @border; border-radius: 8px;
            padding: 5px 24px 5px 9px; font-family: "@instrument", "@sans"; font-size: 13px; min-height: 20px;
            selection-background-color: @selection; selection-color: @heading; }
        QAbstractSpinBox:focus { border-color: @muted; }
        QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin: border; width: 22px;
            border: 0; background: transparent; }
        QAbstractSpinBox::up-button { subcontrol-position: top right; margin-top: 2px; }
        QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin-bottom: 2px; }
        QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: @hover; border-radius: 5px; }
        QAbstractSpinBox::up-arrow { image: url(:/branding/step-up-@step.png); width: 10px; height: 11px; }
        QAbstractSpinBox::down-arrow { image: url(:/branding/step-down-@step.png); width: 10px; height: 11px; }
        QCheckBox, QRadioButton { spacing: 8px; background: transparent; }
        QCheckBox::indicator, QListView::indicator, QTreeView::indicator, QRadioButton::indicator {
            width: 16px; height: 16px; background: @paper; border: 1px solid @muted; border-radius: 4px; }
        QRadioButton::indicator { border-radius: 9px; }
        QCheckBox::indicator:hover, QRadioButton::indicator:hover { border-color: @heading; }
        QCheckBox::indicator:focus { border-color: @accent; }
        QCheckBox::indicator:checked, QListView::indicator:checked, QTreeView::indicator:checked {
            background: @primary; border-color: @primary; image: url(:/branding/tick-@tick.png); }
        QCheckBox::indicator:indeterminate, QTreeView::indicator:indeterminate { background: @muted; }
        QRadioButton::indicator:checked { background: @paper; border: 5px solid @primary; width: 8px; height: 8px; }
        QCheckBox::indicator:disabled { background: @sidebar; border-color: @border; }
        QProgressBar { background: @border; border: 0; border-radius: 1px; }
        QProgressBar::chunk { background: @text; border-radius: 1px; }
        QSlider { background: transparent; }
        QSlider::groove:horizontal { height: 2px; background: @border; }
        QSlider::sub-page:horizontal { background: @muted; }
        QSlider::handle:horizontal { width: 14px; margin: -6px 0; border-radius: 7px; background: @primary; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: @accent; }
        QSlider::handle:horizontal:disabled { background: @border; }
        QTabWidget::pane { border: 0; border-top: 1px solid @border; }
        QTabBar::tab { background: transparent; color: @muted; padding: 10px 16px; border-bottom: 2px solid transparent; }
        QTabBar::tab:hover { color: @heading; }
        QTabBar::tab:selected { color: @heading; border-bottom-color: @accent; }

        /* Tonight and the command panel */
        QWidget#homeView { background: transparent; }
        QLabel#homeDate { color: @heading; font-family: "@serif"; font-size: 40px; font-weight: 600; }
        QLabel#homeSky { color: @muted; font-size: 14px; }
        QLabel#homeSection { color: @heading; font-family: "@serif"; font-size: 17px; font-weight: 600; }
        QLabel#homeNote { color: @muted; font-size: 12px; }
        QPushButton#homeRow { background: transparent; border: 0; border-radius: 9px; padding: 0; }
        QPushButton#homeRow:hover { background: @hover; }
        QPushButton#homeRow:focus { background: @hover; border: 1px solid @accent; }
        QPushButton#homeLink { background: transparent; border: 0; color: @text; padding: 2px 4px;
            font-size: 12px; text-decoration: underline; }
        QPushButton#homeLink:hover { color: @heading; }
        QDialog#commandPalette { background: @panel; border: 1px solid @border; }
        QLineEdit#commandInput { background: transparent; border: 0; border-bottom: 1px solid @border;
            border-radius: 0; padding: 16px 20px; font-size: 17px; color: @heading; }
        QListWidget#commandList { background: transparent; border: 0; padding: 6px; }
        QLabel#commandFooter { color: @muted; font-size: 12px; padding: 8px 20px 12px 20px; }

        /* Sticky notes */
        QWidget#stickyNoteWindow { background: @paper; border: 1px solid @border; }
        QFrame#stickyHeader { background: @title; border: 0; }
        QFrame#stickyBody { background: @paper; }
        QLabel#stickyTitle { color: @heading; font-family: "@serif"; font-size: 16px; }
        QTextEdit#stickyEditor { background: @paper; font-size: 12pt; padding: 0; }
        QToolButton#stickyPinButton:checked { background: transparent; color: @accent; }
        QWidget#opacityPanel { background: @panel; min-width: 240px; }
        QLabel#opacityTitle { font-size: 12px; font-weight: 600; }
        QLabel#opacityValue { color: @text; font: 13px "@instrument"; }
        QLabel#opacityHint { color: @muted; font-size: 11px; }

        /* Star map */
        QWidget#starMapView { background: transparent; }
        QLabel#starMapTitle { color: @heading; font-family: "@serif"; font-size: 17px; font-weight: 600; }
        QLabel#starMapSummary, QLabel#starMapMatches, QLabel#starMapHelp { color: @muted; font-size: 12px; }
        QLineEdit#starMapSearch { background: @hover; border: 1px solid transparent; padding: 6px 7px; border-radius: 9px; }
        QLineEdit#starMapSearch:focus { background: @paper; border-color: @muted; }
        QToolButton[starStage="true"] { color: @muted; font-size: 12px; padding: 5px 9px; border-radius: 8px; }
        QToolButton[starStage="true"]:hover { color: @heading; }
        QToolButton[starStage="true"]:checked { color: @heading; background: @selected; }
        QWidget#starMapLegend QCheckBox { color: @muted; font-size: 12px; }
        QFrame#starMapCard { background: @panel; border: 1px solid @border; border-radius: 12px; }
        QLabel#starCardTitle { color: @heading; font-family: "@serif"; font-size: 18px; font-weight: 600; }
        QLabel#starCardNote { color: @muted; font-size: 12px; }
        QLabel#starCardText { color: @text; font-size: 13px; }
        QPushButton#starCardLink { background: transparent; border: 0; color: @text; text-align: left;
            padding: 6px 7px; border-radius: 7px; font-size: 13px; }
        QPushButton#starCardLink:hover { background: @hover; color: @heading; }

        /* Web library */
        QFrame#styleWorkspaceHeader { background: transparent; border: 0; border-bottom: 1px solid @border; }
        QLabel#styleWorkspaceHeading { color: @heading; font-family: "@serif"; font-size: 19px; font-weight: 600; }
        QLabel#styleProjectLocation { color: @muted; font-size: 12px; }
        QLabel#styleStageBadge { color: @text; background: @selected; border-radius: 8px; padding: 5px 10px; font-size: 12px; }
        QLabel#stylePreviewStatus, QLabel#styleLibraryMessage, QLabel#styleAssetDetails,
        QLabel#styleProjectStatus { color: @muted; font-size: 12px; }
        QLabel#styleLibraryEmpty { color: @heading; font-family: "@serif"; font-size: 22px; font-weight: 600; }
        QLabel#stylePreviewPlaceholder { color: @text; font-size: 14px; }
        QListWidget#styleProjects, QListWidget#styleGallery { background: transparent; border: 0; outline: none; }
        QListWidget#styleGallery { padding: 10px 14px; }
        QListWidget#styleAssets { background: transparent; border: 0; }
        QListWidget#styleAssets::item { border-radius: 9px; padding: 8px 4px; color: @text; }
        QListWidget#styleAssets::item:hover { background: @hover; }
        QListWidget#styleAssets::item:selected { background: @selected; color: @heading; }
        QWidget#styleOverview { background: transparent; }
        QPushButton#returnToNotesButton { background: transparent; border: 1px solid transparent; color: @muted; padding: 6px 8px; }
        QPushButton#returnToNotesButton:hover { background: @hover; color: @heading; }
        QPushButton#addStyleProject { background: @primary; border: 1px solid @primary; border-radius: 9px; padding: 0; }
        QPushButton#addStyleProject:hover { background: @primaryHover; border-color: @primaryHover; }
        QTabWidget#styleTabs::pane { border: 0; }

        /* AI library */
        QWidget#memoryPage { background: @panel; }
        QComboBox#memoryLibraryChooser, QComboBox#memoryProjectEvidence, QComboBox#memoryGuideChooser {
            background: @paper; border: 1px solid @border; border-radius: 8px; }
        QPlainTextEdit#memoryGuidePreview, QPlainTextEdit#memoryProposalDiff {
            background: @paper; border: 1px solid @border; border-radius: 8px; padding: 12px; }
        QTreeWidget#memoryProjects { background: @paper; border-radius: 8px; }
        QLabel#memoryStatus { color: @muted; padding: 6px 0; }
    )");
    const auto& t = theme();
    // Longer names come first so that @primaryText is never read as @primary.
    const QList<QPair<QString, QString>> tokens = {
        {"@sans", sansFamily()}, {"@serif", serifFamily()}, {"@instrument", instrumentFamily()},
        {"@display", profile().serif ? serifFamily() : sansFamily()},
        {"@typeSize", profile().compact ? "26px" : profile().id == "reading" ? "40px" : "36px"},
        {"@toolbar", profile().id == "desk"
            ? "background: transparent; border: 0; border-top: 1px solid @border; border-bottom: 1px solid @border;"
            : "background: @panel; border: 1px solid @border; border-radius: 13px;"},
        {"@primaryHover", (t.primary.lightness() > 128 ? t.primary.lighter(108) : t.primary.lighter(135)).name()},
        {"@primaryText", t.primaryText.name()}, {"@primary", t.primary.name()},
        {"@accentText", t.accentText.name()}, {"@selection", t.selection.name()}, {"@selected", t.selected.name()},
        {"@heading", t.heading.name()}, {"@success", t.success.name()},
        {"@sidebar", t.sidebar.name()}, {"@border", t.border.name()},
        {"@accent", t.accent.name()}, {"@muted", t.muted.name()}, {"@hover", t.hover.name()},
        {"@title", t.titleBar.name()}, {"@paper", t.paper.name()}, {"@panel", t.panel.name()},
        {"@rail", t.rail.name()}, {"@text", t.text.name()},
        {"@step", t.id == "redlamp" ? "warm" : "cool"},
        {"@tick", t.primaryText.lightness() > 128 ? "light" : "dark"},
        {"@veil", QStringLiteral("rgba(%1,%2,%3,150)").arg(t.rail.red()).arg(t.rail.green()).arg(t.rail.blue())}
    };
    for (const auto& token : tokens) css.replace(token.first, token.second);
    return css;
}
} // namespace NocturneUi

void NocturneComboBox::paintEvent(QPaintEvent* event)
{
    QComboBox::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(NocturneUi::theme().muted, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const qreal x = width() - 14;
    const qreal y = height() / 2.0;
    QPainterPath arrow;
    arrow.moveTo(x - 3, y - 1.5); arrow.lineTo(x, y + 1.5); arrow.lineTo(x + 3, y - 1.5);
    p.drawPath(arrow);
}

MoonLogo::MoonLogo(QWidget* parent, int size) : QWidget(parent)
{
    setFixedSize(size, size);
}
void MoonLogo::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    NocturneUi::paintMoonMark(painter, rect(), NocturneUi::theme().primary);
}

NocturneBackdrop::NocturneBackdrop(QWidget* parent) : QWidget(parent) {}
void NocturneBackdrop::setScene(int width, int height, int intensity)
{
    if (m_sceneWidth == width && m_sceneHeight == height && m_intensity == intensity) return;
    m_sceneWidth = width;
    m_sceneHeight = height;
    m_intensity = intensity;
    update();
}
void NocturneBackdrop::paintEvent(QPaintEvent* event)
{
    QPainter p(this);
    const auto& t = NocturneUi::theme();
    QLinearGradient hull(0, 0, 0, height());
    hull.setColorAt(0, t.titleBar);
    hull.setColorAt(1, t.rail);
    p.fillRect(event->rect(), hull);
    const QRect scene(0, height() - m_sceneHeight, m_sceneWidth, m_sceneHeight);
    if (m_sceneHeight > 0 && scene.intersects(event->rect()))
        NocturneUi::paintHorizon(p, scene, m_intensity);
    if (!window()->isMaximized() && !window()->isFullScreen()) {
        p.setPen(t.border);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
}
NocturneGlassPanel::NocturneGlassPanel(QWidget* parent) : QFrame(parent) {}
void NocturneGlassPanel::paintEvent(QPaintEvent*) {} // the hull behind shows through
NocturnePaperPanel::NocturnePaperPanel(QWidget* parent) : QFrame(parent) {}
void NocturnePaperPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(NocturneUi::theme().paper);
    p.drawRoundedRect(rect(), NocturneUi::SheetRadius, NocturneUi::SheetRadius);
}

NocturneTodoDelegate::NocturneTodoDelegate(QObject* parent) : QStyledItemDelegate(parent) {}
void NocturneTodoDelegate::paint(QPainter* p, const QStyleOptionViewItem& option,
                                 const QModelIndex& index) const
{
    using namespace NocturneUi;
    p->save(); p->setRenderHint(QPainter::Antialiasing);
    const bool done = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
    const QRectF row = QRectF(option.rect).adjusted(0, 1, -1, -1);
    if (option.state.testFlag(QStyle::State_MouseOver)) {
        p->setPen(Qt::NoPen);
        p->setBrush(theme().hover);
        p->drawRoundedRect(row,7,7);
    }
    const QPointF center(row.left() + 12, row.center().y());
    p->setPen(QPen(done ? theme().muted : theme().text, 1.2));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(center, 7.5, 7.5);
    if (done) {
        p->setPen(QPen(theme().success, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath check; check.moveTo(center + QPointF(-4, 0));
        check.lineTo(center + QPointF(-1, 3)); check.lineTo(center + QPointF(4, -3)); p->drawPath(check);
    }
    QFont f(sansFamily()); f.setPixelSize(profile().compact ? 13 : 14); f.setStrikeOut(done);
    p->setFont(f); p->setPen(done ? theme().muted : theme().text);
    const QString source = index.data(Qt::UserRole + 3).toString();
    const QRectF textRect = row.adjusted(32, 4, -5, source.isEmpty() ? -4 : -21);
    p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                p->fontMetrics().elidedText(index.data().toString().simplified(), Qt::ElideRight, qMax(1, qRound(textRect.width()))));
    if (!source.isEmpty()) {
        f.setStrikeOut(false); f.setPixelSize(11);
        p->setFont(f); p->setPen(theme().muted);
        const auto sourceRect = QRectF(textRect.left(),textRect.bottom(),textRect.width(),17);
        p->drawText(sourceRect,Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(source,Qt::ElideRight,qRound(sourceRect.width())));
    }
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        p->setPen(QPen(theme().accent, 1, Qt::DotLine)); p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(row, 4, 4);
    }
    p->restore();
}
QSize NocturneTodoDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const
{
    const bool linked = !index.data(Qt::UserRole + 3).toString().isEmpty();
    return {0, (NocturneUi::profile().compact ? 35 : 45) + (linked ? 15 : 0)};
}

bool NocturneTodoDelegate::editorEvent(QEvent* event, QAbstractItemModel* model,
                                       const QStyleOptionViewItem& option, const QModelIndex& index)
{
    if (!model || !(index.flags() & Qt::ItemIsEnabled) || !(index.flags() & Qt::ItemIsUserCheckable))
        return false;
    bool toggle = false;
    if (event->type() == QEvent::MouseButtonRelease) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        toggle = mouse->button() == Qt::LeftButton && option.rect.contains(mouse->position().toPoint())
            && mouse->position().x() <= option.rect.left() + 30;
    } else if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        toggle = key == Qt::Key_Space || key == Qt::Key_Select;
    }
    if (toggle)
        return model->setData(index, index.data(Qt::CheckStateRole).toInt() == Qt::Checked
                                    ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    return false;
}

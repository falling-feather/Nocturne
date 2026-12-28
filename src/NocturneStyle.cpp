#include "NocturneStyle.h"
#include "Appearance.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QFontDatabase>
#include <QIconEngine>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmapCache>
#include <QStyleOptionViewItem>
#include <QTranslator>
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

const NocturneUi::Theme themes[] = {
    { "night", "夜航 · 墨蓝暖金",
      "#0B1120", "#0E1525", "#111B2E", "#151F32", "#111B2C", "#263349",
      "#E0E6F0", "#9EADC5", "#EDCB91", "#262031", "#2B3951", "#202F46", "#91C8B5", "#F5EDDE" },
    { "harbor", "雾港 · 青灰银月",
      "#0A191E", "#102329", "#13292F", "#1A3036", "#142A30", "#2B434B",
      "#DEEBE8", "#9EB7B7", "#94D7C4", "#10302C", "#264943", "#233D41", "#9BC7B0", "#E0F5EC" },
    { "moonlight", "月白 · 清朗纸页",
      "#E4EAF0", "#F0F3F6", "#F1F4F6", "#FCFBF8", "#F3F5F6", "#DBE2E7",
      "#293A4B", "#607180", "#386586", "#FFFFFF", "#D7E4EF", "#E4EAF1", "#367765", "#182E41" },
    { "starsea", "星海 · 深蓝星光",
      "#080E24", "#0D1732", "#102043", "#14284A", "#102040", "#253F64",
      "#E2ECFC", "#A5BBDC", "#83D9F7", "#081B34", "#204366", "#1B3457", "#92D9CB", "#EAF5FF" }
};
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
    case G::Settings:
        p.drawEllipse(QRectF(8, 8, 8, 8));
        path.moveTo(9, 2); path.lineTo(15, 2); path.lineTo(16, 5);
        path.lineTo(19, 5); path.lineTo(22, 10); path.lineTo(20, 12);
        path.lineTo(22, 15); path.lineTo(19, 20); path.lineTo(16, 19);
        path.lineTo(15, 22); path.lineTo(9, 22); path.lineTo(8, 19);
        path.lineTo(5, 20); path.lineTo(2, 15); path.lineTo(4, 12);
        path.lineTo(2, 10); path.lineTo(5, 5); path.lineTo(8, 5); path.closeSubpath();
        p.drawPath(path); break;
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
    case G::Memory:
        p.drawEllipse(QRectF(5,5,14,14));p.drawEllipse(QRectF(9,9,6,6));
        path.moveTo(3,8);path.cubicTo(8,0,25,8,21,16);path.cubicTo(17,24,0,17,3,8);p.drawPath(path);break;
    }
}
}

namespace NocturneUi {
const Theme& theme() { return themes[currentTheme]; }
QList<Theme> availableThemes() { QList<Theme> result;for(const auto& t:themes)result.append(t);return result; }

void setTheme(const QString& id)
{
    currentTheme = 0;
    for (int i = 0; i < int(sizeof(themes)/sizeof(themes[0])); ++i)
        if (themes[i].id == id) currentTheme = i;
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
        painter->setPen(QPen(ink(mode, state), 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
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
        QColor color = m_tone.isValid() ? m_tone : state == QIcon::On ? theme().accent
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
        ? theme().accentText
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

void applyPalette()
{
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
    p.setColor(QPalette::Highlight, t.selected);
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
                  selection-background-color: @selected; selection-color: @text; }
        QMainWindow, QWidget#windowShell { background: @paper; }
        QFrame#appTitleBar { background: @title; border-bottom: 1px solid @border; }
        QFrame#toolRail, QWidget#logoCell { background: @rail; border: 0; }
        QFrame#navigation { background: @sidebar; border-right: 1px solid @border; }
        QFrame#styleNavigation { background: @sidebar; border-right: 1px solid @border; }
        QFrame#styleLibraryBody { background: @paper; }
        QFrame#styleWorkspaceHeader { background: @paper; border-bottom: 1px solid @border; }
        QLabel#styleWorkspaceHeading { font-size: 15px; }
        QLabel#styleStageBadge { color: @accent; background: @selected;
            border-radius: 5px; padding: 5px 9px; font-size: 11px; }
        QLabel#stylePreviewStatus, QLabel#styleLibraryMessage, QLabel#styleAssetDetails,
        QLabel#styleProjectStatus { color: @muted; font-size: 12px; }
        QLabel#styleLibraryEmpty, QLabel#stylePreviewPlaceholder { color: @muted; font-size: 16px; }
        QListWidget#styleProjects { background: transparent; border: 0; outline: none; }
        QListWidget#styleProjects::item { border: 0; border-radius: 6px; padding: 5px 10px; }
        QListWidget#styleProjects::item:selected { background: @selected; color: @text; }
        QListWidget#styleProjects::item:hover { background: @hover; }
        QTabWidget#styleTabs::pane { border: 0; }
        QTabWidget#styleTabs QTabBar::tab { background: @panel; color: @muted;
            padding: 11px 20px; border-bottom: 2px solid transparent; }
        QTabWidget#styleTabs QTabBar::tab:selected { color: @accent; border-bottom-color: @accent; }
        QFrame#todoPane { background: @panel; border-left: 1px solid @border; }
        QFrame#editorPane { background: @paper; }
        QWidget#writingColumn, QFrame#editorFooter { background: transparent; border: 0; }
        QFrame#documentHeader { background: transparent; border: 0; border-bottom: 1px solid @border; }
        QFrame#formatBar { @toolbar }
        QFrame#formatBar QToolButton { padding: 0; border-radius: 6px; color: @text; }
        QFrame#formatBar QToolButton:checked { background: @selected; color: @accent; }
        QToolButton#boldButton { font: bold 15px "Segoe UI"; }
        QToolButton#italicButton { font: italic 17px "Georgia"; }
        QToolButton#underlineButton { font: 15px "Segoe UI"; text-decoration: underline; }
        QToolButton#formulaButton { font: 16px "Cambria Math"; }
        QToolButton#appearanceButton { padding: 4px 8px; color: @text; }
        QToolButton#appearanceButton:hover { background: @selected; color: @accent; }
        QLabel { background: transparent; border: 0; }
        QLabel#titleBrandName { color: @heading; font-family: "@serif"; font-size: 22px; font-weight: 600; }
        QLabel#titleBrandEnglish { color: @muted; font-family: "Segoe UI";
            font-size: 10px; letter-spacing: 2px; }
        QLabel#searchHint { color: @muted; font-family: "Segoe UI"; font-size: 11px; }
        QLabel#storageLocation, QLabel#spaceHint { color: @muted; font-size: 12px; }
        QLabel#storageOperationStatus { color: @accent; font-size: 12px; }
        QLabel#libraryCount { color: @muted; background: @hover; font: 12px "Segoe UI";
            padding: 2px 7px; border-radius: 8px; }
        QLabel#sectionCaption, QLabel#panelTitle { font-size: 19px; color: @heading; font-weight: 600; }
        QToolButton#footerFocusButton { font-size: 12px; padding: 1px 5px; }
        QLabel#mutedLabel, QLabel#noteCount, QLabel#noteMeta, QLabel#wordCount,
        QLabel#todoSummary, QLabel#emptyHint { color: @muted; font-size: 12px; }
        QLabel#saveState, QLabel#saveHint { color: @success; font-size: 12px; }
        QLabel#emptyHeading { color: @heading; font-size: 24px; font-family: "@serif"; }
        QFrame#separator, QFrame#toolSeparator { background: @border; border: 0; }
        QLineEdit, QKeySequenceEdit { background: @panel; color: @text;
            border: 1px solid @border; border-radius: 6px; padding: 7px 10px; font-size: 12px; }
        QLineEdit:focus, QKeySequenceEdit:focus { border-color: @accent; }
        QLineEdit:disabled { color: @muted; background: @sidebar; }
        QLineEdit#titleEdit { background: transparent; color: @heading; border: 0;
            padding: 0; font-family: "@display"; font-size: @typeSize; font-weight: 600; }
        QLineEdit#searchEdit, QLineEdit#todoInput { background: @hover; padding: 6px 7px;
            border-radius: 8px; font-size: 13px; }
        QLineEdit#searchEdit:focus, QLineEdit#todoInput:focus { background: @paper; border-color: @accent; }
        QPlainTextEdit, QTableView { background: @paper; border: 1px solid @border; gridline-color: @border; }
        QPlainTextEdit#sourceEditor { border: 0; font-family: "Consolas"; font-size: 12pt; }
        QTextEdit { background: @paper; color: @text; border: 0; font-size: 12pt; }
        QTextEdit#noteEditor { padding: 0; }
        QPushButton { background: @selected; color: @text; border: 1px solid @border;
            border-radius: 6px; padding: 7px 11px; font-size: 12px; }
        QPushButton:hover { background: @hover; border-color: @muted; }
        QPushButton:pressed { border-color: @accent; }
        QPushButton:focus, QToolButton:focus { border: 1px solid @accent; }
        QPushButton:disabled { color: @muted; background: @sidebar; }
        QPushButton#primaryButton, QPushButton#roundButton, QPushButton#emptyCreateButton {
            color: @accentText; background: @accent; border: 1px solid @accent; font-weight: 600; }
        QPushButton#primaryButton { padding: 3px 8px; font-size: 13px; }
        QPushButton#primaryButton:hover, QPushButton#roundButton:hover, QPushButton#emptyCreateButton:hover {
            background: @highlight; border-color: @highlight; }
        QPushButton#roundButton { padding: 0; border-radius: 9px; }
        QPushButton#quietButton { border: 0; background: transparent; color: @muted; text-align: left; }
        QPushButton#quietButton:hover { color: @accent; background: @hover; }
        QPushButton#webLibrarySidebarButton, QToolButton#starMapButton {
            background: transparent; color: @muted; border: 1px solid transparent;
            padding: 4px; font-size: 12px; }
        QPushButton#webLibrarySidebarButton:hover, QToolButton#starMapButton:hover { background: @hover; color: @text; }
        QToolButton#starMapButton:checked { background: @selected; color: @accent; }
        QToolButton[noteView="true"] { font-size: 13px; border: 0; border-radius: 0;
            min-height: 22px; border-bottom: 2px solid transparent; }
        QToolButton[noteView="true"]:checked { color: @accent; background: transparent; border-bottom: 2px solid @accent; }
        QToolButton#catalogFilterToggle { font-size: 12px; min-height: 20px; }
        QToolButton#itemMetadataButton, QToolButton#footerFocusButton { color: @muted; }
        QFrame#documentHeader QToolButton { padding: 4px 5px; border-radius: 7px; }
        QFrame#documentHeader QToolButton:checked { color: @accent; }
        QToolButton#itemMetadataButton { font-size: 12px; padding: 2px 6px; }
        QToolButton#itemMetadataButton:hover { color: @accent; background: @hover; }
        QToolButton { background: transparent; color: @muted; border: 1px solid transparent;
            border-radius: 5px; padding: 3px; font-size: 13px; }
        QToolButton:hover { background: @hover; color: @text; }
        QToolButton:checked { background: @selected; color: @accent; }
        QToolButton[railButton="true"], QPushButton#secondaryButton {
            background: transparent; border: 1px solid transparent; border-radius: 7px; padding: 0; }
        QToolButton[railButton="true"]:hover, QPushButton#secondaryButton:hover { background: @hover; }
        QToolButton[railButton="true"]:checked { background: @selected; border-color: transparent; }
        QToolButton::menu-indicator, QPushButton::menu-indicator { image: none; width: 0; height: 0; }
        QToolButton#windowCloseButton:hover, QToolButton#stickyCloseButton:hover {
            background: #A64B52; color: #FFFFFF; }
        QToolButton[windowControl="true"] { border: 0; border-radius: 0; }
        QComboBox { background: transparent; color: @text; border: 1px solid transparent;
            border-radius: 5px; padding: 5px 8px; font-size: 12px; min-height: 22px; }
        QComboBox:hover { background: @hover; }
        QComboBox:focus { border-color: @accent; }
        QComboBox::drop-down { border: 0; width: 22px; }
        QComboBox#fontSizeCombo { min-height: 20px; padding: 2px 5px; }
        QComboBox#noteFolderCombo, QComboBox#folderFilter { color: @text; font-size: 13px; }
        QComboBox#fontSizeCombo QLineEdit { padding: 0; border: 0;
            background: transparent; font-family: "Segoe UI"; font-size: 12px; }
        QToolButton#colorButton { border-bottom: 2px solid @accent; border-radius: 0; }
        QComboBox QAbstractItemView { background: @panel; color: @text;
            border: 1px solid @border; selection-background-color: @selected; selection-color: @text;
            outline: none; padding: 4px; }
        QComboBox QAbstractItemView::item { min-height: 30px; padding: 3px 8px; }
        QListWidget { background: transparent; color: @text; border: 0; outline: none; }
        QListWidget#noteList::item, QListWidget#todoList::item { padding: 0; border: 0; background: transparent; }
        QMenuBar { background: transparent; color: @muted; padding: 0; spacing: 3px; font-size: 12px; }
        QMenuBar::item { background: transparent; color: @muted; padding: 7px 10px; border-radius: 5px; }
        QMenuBar::item:selected, QMenuBar::item:pressed { background: @hover; color: @text; }
        QMenu { background: @panel; color: @text; border: 1px solid @border; padding: 6px; }
        QMenu::item { padding: 9px 32px 9px 14px; background: transparent; color: @text; border-radius: 4px; }
        QMenu::item:selected { background: @selected; color: @text; }
        QMenu::item:disabled { color: @muted; }
        QMenu::separator { height: 1px; background: @border; margin: 5px 8px; }
        QToolTip { background: @panel; color: @text; border: 1px solid @border; padding: 6px 9px; }
        QDialog, QMessageBox { background: @panel; color: @text; }
        QDialog[nocturneDialog="true"] { border: 1px solid @border; }
        QFrame#dialogHeader { background: @title; border-bottom: 1px solid @border; }
        QWidget#dialogBody { background: @panel; }
        QLabel#dialogCaption { color: @heading; font-size: 14px; font-weight: 600; }
        QWidget#designContents, QScrollArea#designScroll { background: @panel; border: 0; }
        QLabel#designHeading { color: @heading; font-size: 15px; font-weight: 600; }
        QLabel#designValue { color: @accent; font: 13px "Segoe UI"; }
        QPushButton#resetDesign { background: transparent; color: @muted; border: 1px solid transparent; }
        QPushButton#resetDesign:hover { background: @hover; color: @text; }
        QPushButton#saveDesign:hover { background: @highlight; }
        QLabel#dialogHeading { color: @heading; font-family: "@serif"; font-size: 25px; }
        QLabel#dialogMessage { color: @muted; font-size: 13px; }
        QPushButton[primaryAction="true"], QPushButton#hotkeyApplyButton,
        QPushButton#collectStickiesAccept { background: @accent; color: @accentText;
            border-color: @accent; padding: 8px 18px; }
        QPushButton[primaryAction="true"]:disabled { background: @selected; color: @muted; border-color: @border; }
        QTreeView, QListView { background: @paper; color: @text; border: 1px solid @border;
            selection-background-color: @selected; selection-color: @text; }
        QListWidget#noteList, QListWidget#todoList { background: transparent; border: 0; }
        QTreeWidget#noteList { background: transparent; border: 0; outline: none; }
        QHeaderView::section { background: @panel; color: @muted; border: 0;
            border-bottom: 1px solid @border; padding: 6px; }
        QLabel#collectHeading, QLabel#hotkeyHeading { color: @heading; font-family: "@serif"; }
        QLabel#collectEyebrow, QLabel#hotkeyEyebrow { color: @accent; font-size: 9px; letter-spacing: 2px; }
        QLabel#collectHint, QLabel#hotkeyHint, QLabel#hotkeyValidationLabel { color: @muted; font-size: 12px; }
        QLabel#collectFormLabel, QLabel#hotkeyFormLabel { color: @text; }
        QListWidget#collectStickyList { background: @paper; border: 1px solid @border; border-radius: 6px; }
        QListWidget#collectStickyList::item { color: @text; padding: 10px; border-bottom: 1px solid @border; }
        QListWidget#collectStickyList::item:selected { background: @selected; }
        QCheckBox { spacing: 8px; }
        QCheckBox::indicator { width: 16px; height: 16px; }
        QProgressBar { background: @border; border: 0; border-radius: 2px; }
        QProgressBar::chunk { background: @accent; border-radius: 2px; }
        QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }
        QScrollBar::handle:vertical { background: @border; min-height: 28px; border-radius: 3px; }
        QScrollBar::handle:vertical:hover { background: @muted; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QWidget#stickyNoteWindow { background: @paper; border: 1px solid @border; }
        QFrame#stickyHeader { background: @title; border: 0; border-top: 2px solid @accent;
            border-bottom: 1px solid @border; }
        QFrame#stickyBody { background: @paper; }
        QLabel#stickyTitle { color: @heading; font-family: "@serif"; font-size: 16px; }
        QTextEdit#stickyEditor { background: @paper; font-size: 12pt; padding: 0; }
        QToolButton#stickyPinButton:checked { background: transparent; color: @accent; }
        QWidget#opacityPanel { background: @panel; min-width: 240px; }
        QLabel#opacityTitle { font-size: 12px; font-weight: 600; }
        QLabel#opacityValue { color: @accent; font-size: 12px; }
        QLabel#opacityHint { color: @muted; font-size: 11px; }
        QSlider::groove:horizontal { height: 4px; background: @border; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: @accent; }
        QSlider::handle:horizontal { width: 14px; margin: -5px 0;
            border-radius: 7px; background: @accent; }
        QTabWidget::pane { border: 1px solid @border; border-radius: 9px; }
        QTabBar::tab { background: @panel; color: @muted; padding: 10px 18px; border-bottom: 2px solid transparent; }
        QTabBar::tab:selected { color: @accent; border-bottom-color: @accent; }
        QWidget#memoryPage { background: @panel; }
        QComboBox#memoryLibraryChooser, QComboBox#memoryProjectEvidence, QComboBox#memoryGuideChooser { background: @paper; border: 1px solid @border; border-radius: 7px; }
        QPlainTextEdit#memoryGuidePreview, QPlainTextEdit#memoryProposalDiff { background: @paper; border: 1px solid @border; border-radius: 7px; padding: 12px; }
        QTreeWidget#memoryProjects { background: @sidebar; border-radius: 8px; }
        QLabel#memoryStatus { color: @muted; padding: 6px 0; }
    )");
    const auto& t = theme();
    const QList<QPair<QString, QString>> tokens = {
        {"@sans", sansFamily()}, {"@serif", serifFamily()},
        {"@display", profile().serif ? serifFamily() : sansFamily()},
        {"@typeSize", profile().compact ? "27px" : profile().id == "reading" ? "36px" : "34px"},
        {"@toolbar", profile().id == "desk"
            ? "background: @paper; border: 0; border-bottom: 1px solid @border;"
            : "background: @sidebar; border: 1px solid @border; border-radius: 12px;"},
        {"@highlight", t.accent.lighter(112).name()},
        {"@accentText", t.accentText.name()}, {"@selected", t.selected.name()},
        {"@heading", t.heading.name()}, {"@success", t.success.name()},
        {"@sidebar", t.sidebar.name()}, {"@border", t.border.name()},
        {"@accent", t.accent.name()}, {"@muted", t.muted.name()}, {"@hover", t.hover.name()},
        {"@title", t.titleBar.name()}, {"@paper", t.paper.name()}, {"@panel", t.panel.name()},
        {"@rail", t.rail.name()}, {"@text", t.text.name()}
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
    NocturneUi::paintMoonMark(painter, rect(), NocturneUi::theme().accent);
}
void OrbitStrip::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    const int w = qMin(width(), 440);
    if (w >= 80)
        NocturneUi::paintOrbits(painter, QRect(width()-w,0,w,height()), NocturneUi::theme().accent,
                                NocturneUi::profile().landscape);
}

NocturneBackdrop::NocturneBackdrop(QWidget* parent) : QWidget(parent) {}
void NocturneBackdrop::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(), NocturneUi::theme().paper);
}
NocturneGlassPanel::NocturneGlassPanel(bool onRight, QWidget* parent)
    : QFrame(parent), m_onRight(onRight) {}
void NocturneGlassPanel::setLandscapeHeight(int height)
{
    m_landscapeHeight = height;
    update();
}
void NocturneGlassPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), m_onRight ? NocturneUi::theme().panel : NocturneUi::theme().sidebar);
    if (m_landscapeHeight > 0)
        NocturneUi::paintHorizon(p,QRect(0,height()-m_landscapeHeight,width()-1,m_landscapeHeight),
                                 NocturneUi::theme().sidebar,NocturneUi::profile().landscape);
    p.setPen(NocturneUi::theme().border);
    const int x = m_onRight ? 0 : width() - 1;
    p.drawLine(x, 0, x, height());
}
NocturnePaperPanel::NocturnePaperPanel(QWidget* parent) : QFrame(parent) {}
void NocturnePaperPanel::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(), NocturneUi::theme().paper);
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
    p->setPen(QPen(done ? theme().accent : theme().muted, 1.3));
    p->setBrush(done ? QBrush(theme().accent) : Qt::NoBrush);
    p->drawEllipse(center, 8, 8);
    if (done) {
        p->setPen(QPen(theme().accentText, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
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

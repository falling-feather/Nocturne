#pragma once

#include <QFrame>
#include <QColor>
#include <QIcon>
#include <QList>
#include <QStringList>
#include <QComboBox>
#include <QStyledItemDelegate>
#include <QWidget>

class QEvent;
class QMenu;
class QPaintEvent;

namespace NocturneUi {

// Palettes share one native widget tree and vector icons.
struct Theme {
    QString id, name;
    QColor rail, titleBar, sidebar, paper, panel, border;
    QColor text, muted, accent, accentText, selected, hover, success, heading;
    // primary fills the one main action; accent only marks where you are.
    QColor primary, primaryText, selection, glow, star;
};

enum class Glyph {
    Notebook, Sticky, Book, Todo, Settings, Palette, Search, Folder,
    Plus, Close, Minimize, Maximize, Restore, Focus, Image, Bullet,
    Numbered, Pin, More, Trash, Chevron, ArrowLeft, Memory, Filter, Refresh, Constellation,
    ArrowRight, Directory, Format, Outline, AlignLeft, AlignCenter, AlignRight, ImageSize, Math, Tag,
    Moon, Command,
    Import, Export, Archive, Drive, Key, History, Rename, Link, Mic, Table, Template, Power, Info, Eye,
    Copy, Cut, Paste, Undo, Redo, Locate, Desktop, Tablet, Phone, Camera, Code, Play, Stop
};

const Theme& theme();
QList<Theme> availableThemes();
void setTheme(const QString& id);
void setCustomThemes(const QList<Theme>& themes);
QColor sceneColor(const QColor& color);

// Palette files live beside the notes, so they follow a data migration.
struct ThemeFiles { QList<Theme> themes; QStringList problems; };
ThemeFiles readThemeFiles(const QString& dataDirectory);
QString themeDirectory(const QString& dataDirectory);
QString writeThemeTemplate(const QString& dataDirectory, const Theme& base, QString* error);
QString styleSheet();
void applyPalette();
QIcon icon(Glyph glyph, const QColor& color = QColor());
void setGlyph(QObject* object, Glyph glyph);
void refreshIcons(QWidget* root);
// Gives every known command its glyph; the same command looks the same everywhere.
void dressMenu(QMenu* menu);
void menuCaption(QMenu* menu, const QString& text);

constexpr int NoteTitleRole = Qt::UserRole + 10;

QString serifFamily();
QString sansFamily();
QString instrumentFamily();
constexpr int SheetRadius = 12;

} // namespace NocturneUi

class MoonLogo final : public QWidget
{
public:
    explicit MoonLogo(QWidget* parent, int size);
protected:
    void paintEvent(QPaintEvent*) override;
};

class NocturneComboBox : public QComboBox
{
public:
    using QComboBox::QComboBox;
protected:
    void paintEvent(QPaintEvent* event) override;
};

class NocturneBackdrop final : public QWidget
{
public:
    explicit NocturneBackdrop(QWidget* parent = nullptr);
    void setScene(int width, int height, int intensity);

protected:
    void paintEvent(QPaintEvent* event) override;
private:
    int m_sceneWidth = 0, m_sceneHeight = 0, m_intensity = 0;
};

class NocturneGlassPanel final : public QFrame
{
public:
    explicit NocturneGlassPanel(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
};

class NocturnePaperPanel final : public QFrame
{
public:
    explicit NocturnePaperPanel(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
};

class NocturneTodoDelegate final : public QStyledItemDelegate
{
public:
    explicit NocturneTodoDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;
    bool editorEvent(QEvent* event,
                     QAbstractItemModel* model,
                     const QStyleOptionViewItem& option,
                     const QModelIndex& index) override;
};

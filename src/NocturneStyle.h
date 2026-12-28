#pragma once

#include <QFrame>
#include <QColor>
#include <QIcon>
#include <QComboBox>
#include <QStyledItemDelegate>
#include <QWidget>

class QEvent;
class QPaintEvent;

namespace NocturneUi {

// Palettes share one native widget tree and vector icons.
struct Theme {
    QString id, name;
    QColor rail, titleBar, sidebar, paper, panel, border;
    QColor text, muted, accent, accentText, selected, hover, success, heading;
};

enum class Glyph {
    Notebook, Sticky, Book, Todo, Settings, Palette, Search, Folder,
    Plus, Close, Minimize, Maximize, Restore, Focus, Image, Bullet,
    Numbered, Pin, More, Trash, Chevron, ArrowLeft, Memory, Filter, Refresh, Constellation,
    ArrowRight, Directory, Format, Outline, AlignLeft, AlignCenter, AlignRight, ImageSize, Math, Tag
};

const Theme& theme();
QList<Theme> availableThemes();
void setTheme(const QString& id);
QString styleSheet();
void applyPalette();
QIcon icon(Glyph glyph, const QColor& color = QColor());
void setGlyph(QObject* object, Glyph glyph);
void refreshIcons(QWidget* root);

constexpr int NoteTitleRole = Qt::UserRole + 10;

QString serifFamily();
QString sansFamily();

} // namespace NocturneUi

class MoonLogo final : public QWidget
{
public:
    explicit MoonLogo(QWidget* parent, int size);
protected:
    void paintEvent(QPaintEvent*) override;
};

class OrbitStrip final : public QWidget
{
public:
    using QWidget::QWidget;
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

protected:
    void paintEvent(QPaintEvent* event) override;
};

class NocturneGlassPanel final : public QFrame
{
public:
    explicit NocturneGlassPanel(bool onRight, QWidget* parent = nullptr);
    void setLandscapeHeight(int height);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_onRight = false;
    int m_landscapeHeight = 0;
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

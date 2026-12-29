#pragma once
#include "NocturneStyle.h"
#include <QElapsedTimer>
#include <QFrame>
#include <QList>

class QAction;
class QTimer;
class QVBoxLayout;

struct QuickRow {
    QAction* action = nullptr;
    NocturneUi::Glyph glyph = NocturneUi::Glyph::Settings;
    QString state;               // what is true now, so the row need not be opened to find out
    QAction* side = nullptr;     // one optional companion, such as "open the folder"
    NocturneUi::Glyph sideGlyph = NocturneUi::Glyph::Folder;
};

// What the helm opens: palettes rise along an arc as moons, layouts are small
// drawings, and each setting says its present state. It owns no settings; every
// control triggers the same QAction as the menus and the command panel.
class QuickPanel final : public QFrame
{
    Q_OBJECT
public:
    explicit QuickPanel(QWidget* parent);
    void setContent(const QString& headline, const QString& detail, const QList<QAction*>& palettes,
                    const QList<QAction*>& layouts, const QList<QuickRow>& rows, const QList<QAction*>& links);
    void openBeside(QWidget* button);
protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void changeEvent(QEvent*) override;
private:
    void place();
    void leaveFor(QAction* action);
    QString m_headline, m_detail, m_hoverName;
    QList<QWidget*> m_moons;
    QVBoxLayout* m_body = nullptr;
    QTimer* m_rise = nullptr;
    QElapsedTimer m_clock;
    qreal m_risen = 1;
};

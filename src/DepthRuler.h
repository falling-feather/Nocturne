#pragma once
#include <QWidget>
class NoteEditor;
class QTimer;

// A sounding line for long notes: heading depth, reading window, click to go.
class DepthRuler final : public QWidget
{
    Q_OBJECT
public:
    explicit DepthRuler(NoteEditor* editor, QWidget* host);
    int markCount() const { return m_marks.size(); }
    void setAllowed(bool allowed);
    void refresh();
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent*) override;
    bool eventFilter(QObject* object, QEvent* event) override;
private:
    struct Mark { int position = 0, level = 1; double depth = 0; QString title; };
    int nearest(const QPoint& point) const;
    void place();
    QRectF track() const;
    NoteEditor* m_editor;
    QTimer* m_timer;
    QList<Mark> m_marks;
    int m_hover = -1;
    bool m_allowed = true;
};

#include "DepthRuler.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"

#include <QAbstractTextDocumentLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTimer>
#include <QToolTip>
#include <algorithm>

DepthRuler::DepthRuler(NoteEditor* editor, QWidget* host) : QWidget(host), m_editor(editor), m_timer(new QTimer(this))
{
    setObjectName("depthRuler");
    setAccessibleName(QStringLiteral("本文标题标尺"));
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    hide();
    m_timer->setSingleShot(true);
    m_timer->setInterval(260);
    connect(m_timer, &QTimer::timeout, this, &DepthRuler::refresh);
    connect(editor->document(), &QTextDocument::contentsChanged, m_timer, qOverload<>(&QTimer::start));
    connect(editor->verticalScrollBar(), &QScrollBar::rangeChanged, m_timer, qOverload<>(&QTimer::start));
    connect(editor->verticalScrollBar(), &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    host->installEventFilter(this);
    editor->installEventFilter(this);
}

void DepthRuler::setAllowed(bool allowed)
{
    m_allowed = allowed;
    if (allowed) m_timer->start(); else hide();
}

QRectF DepthRuler::track() const { return QRectF(0, 10, width() - 8, height() - 20); }

void DepthRuler::place()
{
    auto* host = parentWidget();
    const int top = m_editor->isVisible() ? m_editor->mapTo(host, QPoint()).y() : 0;
    setGeometry(host->width() - 30, top, 30, std::max(0, host->height() - top - 8));
    raise();
}

void DepthRuler::refresh()
{
    m_marks.clear();
    m_hover = -1;
    const bool scrollable = m_editor->verticalScrollBar()->maximum() > 0;
    if (!m_allowed || !m_editor->isVisible() || !scrollable) { hide(); return; }
    auto* document = m_editor->document();
    const double full = std::max(1., document->size().height());
    for (auto block = document->begin(); block.isValid() && m_marks.size() < 240; block = block.next()) {
        const int level = block.blockFormat().headingLevel();
        if (level < 1 || level > 6 || block.text().trimmed().isEmpty()) continue;
        m_marks.append({block.position(), level, document->documentLayout()->blockBoundingRect(block).top() / full,
                        block.text().simplified()});
    }
    place();
    setVisible(m_marks.size() >= 2);
    update();
}

void DepthRuler::paintEvent(QPaintEvent*)
{
    const auto& t = NocturneUi::theme();
    QPainter p(this);
    const auto line = track();
    const auto* bar = m_editor->verticalScrollBar();
    const double total = bar->maximum() + bar->pageStep();
    const double from = bar->value() / total, to = (bar->value() + bar->pageStep()) / total;
    int current = -1;
    for (int i = 0; i < m_marks.size(); ++i)
        if (m_marks[i].depth <= from + (to - from) * .35) current = i;
    p.fillRect(QRectF(line.right() - 1, line.top(), 1, line.height()), t.border);
    p.fillRect(QRectF(line.right() - 1, line.top() + from * line.height(), 1, std::max(6., (to - from) * line.height())), t.muted);
    for (int i = 0; i < m_marks.size(); ++i) {
        const double y = line.top() + m_marks[i].depth * line.height();
        const int length = std::max(4, 15 - 4 * (m_marks[i].level - 1)) + (i == m_hover ? 4 : 0);
        const auto color = i == current ? t.accent : i == m_hover ? t.heading : t.muted;
        p.fillRect(QRectF(line.right() - length, std::round(y), length, i == current || i == m_hover ? 2 : 1), color);
    }
}

int DepthRuler::nearest(const QPoint& point) const
{
    int best = -1;
    double distance = 14;
    for (int i = 0; i < m_marks.size(); ++i) {
        const double d = std::abs(track().top() + m_marks[i].depth * track().height() - point.y());
        if (d < distance) { distance = d; best = i; }
    }
    return best;
}

void DepthRuler::mouseMoveEvent(QMouseEvent* event)
{
    const int hit = nearest(event->position().toPoint());
    if (hit == m_hover) return;
    m_hover = hit;
    update();
    if (hit >= 0) QToolTip::showText(event->globalPosition().toPoint() + QPoint(-20, 8), m_marks[hit].title, this);
    else QToolTip::hideText();
}

void DepthRuler::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    auto* bar = m_editor->verticalScrollBar();
    const int hit = nearest(event->position().toPoint());
    const double depth = hit >= 0 ? m_marks[hit].depth
        : std::clamp((event->position().y() - track().top()) / std::max(1., track().height()), 0., 1.);
    if (hit >= 0) {
        QTextCursor cursor(m_editor->document());
        cursor.setPosition(std::min(m_marks[hit].position, m_editor->document()->characterCount() - 1));
        m_editor->setTextCursor(cursor);
        m_editor->setFocus();
    }
    bar->setValue(int(depth * (bar->maximum() + bar->pageStep())) - (hit >= 0 ? 12 : bar->pageStep() / 2));
}

void DepthRuler::leaveEvent(QEvent*) { m_hover = -1; update(); }

bool DepthRuler::eventFilter(QObject* object, QEvent* event)
{
    const auto type = event->type();
    // Coming back to a note should not leave the edge empty for a moment.
    if (type == QEvent::Show) QTimer::singleShot(0, this, &DepthRuler::refresh);
    if (type == QEvent::Resize || type == QEvent::Show || type == QEvent::Hide) m_timer->start();
    return QWidget::eventFilter(object, event);
}

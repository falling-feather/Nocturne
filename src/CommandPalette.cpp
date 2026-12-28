#include "CommandPalette.h"
#include "NocturneStyle.h"
#include "WindowChrome.h"

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>

namespace {
constexpr int DetailRole = Qt::UserRole + 1, ShortcutRole = Qt::UserRole + 2;
class EntryDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {0, 42}; }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        using namespace NocturneUi;
        const auto& t = theme();
        const bool active = option.state.testFlag(QStyle::State_Selected);
        const QRect row = option.rect.adjusted(4, 1, -4, -1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (active || option.state.testFlag(QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? t.selection : t.hover);
            p->drawRoundedRect(row, 8, 8);
        }
        index.data(Qt::DecorationRole).value<QIcon>().paint(p, QRect(row.left() + 12, row.center().y() - 9, 18, 18),
            Qt::AlignCenter, active ? QIcon::Active : QIcon::Normal);
        int right = row.right() - 14;
        const auto shortcut = index.data(ShortcutRole).toString();
        QFont font(instrumentFamily());
        font.setPixelSize(12);
        p->setFont(font);
        if (!shortcut.isEmpty()) {
            const int width = p->fontMetrics().horizontalAdvance(shortcut);
            p->setPen(active ? t.text : t.muted);
            p->drawText(QRect(right - width, row.top(), width, row.height()), Qt::AlignVCenter, shortcut);
            right -= width + 18;
        }
        font.setFamily(sansFamily());
        font.setPixelSize(14);
        p->setFont(font);
        const int left = row.left() + 42;
        const auto title = p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, (right - left) * 7 / 10);
        const int width = p->fontMetrics().horizontalAdvance(title);
        p->setPen(active ? t.heading : t.text);
        p->drawText(QRect(left, row.top(), width + 2, row.height()), Qt::AlignVCenter, title);
        font.setPixelSize(12);
        p->setFont(font);
        p->setPen(active ? t.text : t.muted);
        const QRect rest(left + width + 14, row.top(), right - left - width - 14, row.height());
        p->drawText(rest, Qt::AlignVCenter, p->fontMetrics().elidedText(index.data(DetailRole).toString(), Qt::ElideRight, std::max(0, rest.width())));
        p->restore();
    }
};
}

CommandPalette::CommandPalette(QList<PaletteEntry> commands, NoteSearch notes, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), m_commands(std::move(commands)), m_notes(std::move(notes))
{
    setObjectName("commandPalette");
    setWindowTitle(QStringLiteral("航令"));
    setModal(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    m_input = new QLineEdit(this);
    m_input->setObjectName("commandInput");
    m_input->setAccessibleName(QStringLiteral("搜索命令与笔记"));
    m_input->setPlaceholderText(QStringLiteral("输入命令名称，或笔记里的文字"));
    m_input->installEventFilter(this);
    layout->addWidget(m_input);
    m_list = new QListWidget(this);
    m_list->setObjectName("commandList");
    m_list->setAccessibleName(QStringLiteral("匹配的命令与笔记"));
    m_list->setItemDelegate(new EntryDelegate(m_list));
    m_list->setMouseTracking(true);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setUniformItemSizes(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(m_list, 1);
    auto* footer = new QLabel(QStringLiteral("↑ ↓ 选择　Enter 执行　Esc 关闭"), this);
    footer->setObjectName("commandFooter");
    layout->addWidget(footer);
    connect(m_input, &QLineEdit::textChanged, this, &CommandPalette::rebuild);
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { accept(m_list->row(item)); });
    rebuild();
    const auto host = parent ? parent->window()->geometry() : QRect(0, 0, 900, 700);
    resize(std::min(660, host.width() - 48), std::min(500, host.height() - 96));
}

void CommandPalette::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    WindowChrome::roundCorners(this);
    if (auto* host = parentWidget())
        move(host->window()->mapToGlobal(QPoint((host->window()->width() - width()) / 2, 54)));
    m_input->setFocus();
}

void CommandPalette::rebuild()
{
    const auto text = m_input->text().simplified();
    const auto words = text.split(' ', Qt::SkipEmptyParts);
    QList<QPair<int, int>> ranked;
    for (int i = 0; i < m_commands.size(); ++i) {
        const auto& entry = m_commands[i];
        int rank = 0;
        bool matches = true;
        for (const auto& word : words) {
            const auto at = entry.title.indexOf(word, 0, Qt::CaseInsensitive);
            if (at < 0 && !entry.detail.contains(word, Qt::CaseInsensitive)) { matches = false; break; }
            rank += at < 0 ? 100 : int(at);
        }
        if (matches) ranked.append({rank, i});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto notes = m_notes ? m_notes(text) : QList<PaletteEntry>();
    m_visible.clear();
    // Before typing, recent notes help most; afterwards an exact command does.
    if (text.isEmpty()) m_visible.append(notes);
    for (const auto& pair : std::as_const(ranked)) m_visible.append(m_commands[pair.second]);
    if (!text.isEmpty()) m_visible.append(notes);
    m_list->clear();
    for (const auto& entry : std::as_const(m_visible)) {
        auto* item = new QListWidgetItem(entry.icon, entry.title, m_list);
        item->setData(DetailRole, entry.detail);
        item->setData(ShortcutRole, entry.shortcut);
    }
    if (m_visible.isEmpty()) {
        auto* item = new QListWidgetItem(QStringLiteral("没有匹配的命令或笔记"), m_list);
        item->setFlags(Qt::NoItemFlags);
    } else m_list->setCurrentRow(0);
}

void CommandPalette::accept(int row)
{
    if (row < 0 || row >= m_visible.size()) return;
    m_chosen = m_visible[row].run;
    QDialog::accept();
}

bool CommandPalette::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        const int count = int(m_visible.size()), row = m_list->currentRow();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) { accept(row); return true; }
        int next = -1;
        if (key == Qt::Key_Down) next = row + 1 >= count ? 0 : row + 1;
        if (key == Qt::Key_Up) next = row <= 0 ? count - 1 : row - 1;
        if (key == Qt::Key_PageDown) next = std::min(count - 1, row + 8);
        if (key == Qt::Key_PageUp) next = std::max(0, row - 8);
        if (next >= 0 && count) { m_list->setCurrentRow(next); return true; }
    }
    return QDialog::eventFilter(object, event);
}

#pragma once
#include <QDialog>
#include <QIcon>
#include <functional>
class QLineEdit;
class QListWidget;

// One place to reach any command or note from the keyboard. Commands are
// collected from the menus, so a new menu action appears here by itself.
struct PaletteEntry {
    QString title, detail, shortcut;
    QIcon icon;
    std::function<void()> run;
};
class CommandPalette final : public QDialog
{
    Q_OBJECT
public:
    using NoteSearch = std::function<QList<PaletteEntry>(const QString& text)>;
    CommandPalette(QList<PaletteEntry> commands, NoteSearch notes, QWidget* parent);
    // The chosen entry runs after the panel has closed.
    std::function<void()> chosen() const { return m_chosen; }
protected:
    bool eventFilter(QObject* object, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
private:
    void rebuild();
    void accept(int row);
    QList<PaletteEntry> m_commands, m_visible;
    NoteSearch m_notes;
    QLineEdit* m_input;
    QListWidget* m_list;
    std::function<void()> m_chosen;
};

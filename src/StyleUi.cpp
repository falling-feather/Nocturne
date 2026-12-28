#include "MainWindow.h"
#include "StyleLibraryView.h"
#include "NocturneDialogs.h"
#include <QAction>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>

void MainWindow::showStyleLibrary()
{
    if (m_styleLibrary && m_workspaceStack->currentWidget() == m_styleLibrary) {
        findChild<QToolButton*>("styleLibraryButton")->setChecked(true);
        return;
    }
    if (!saveCurrentNote()) {
        findChild<QToolButton*>("styleLibraryButton")->setChecked(false);
        return;
    }
    if (!m_styleLibrary) {
        QString error;
        const auto library = StyleLibraryStore(*m_database).ensureLibrary(&error);
        if (library.isEmpty()) {
            NocturneDialogs::critical(this, QStringLiteral("网页资料库"), error);
            return;
        }
        m_styleLibrary = new StyleLibraryView(*m_database, library, m_workspaceStack);
        connect(m_styleLibrary, &StyleLibraryView::notesRequested, this, [this] { showNotes(); });
        m_workspaceStack->addWidget(m_styleLibrary);
    }
    m_focusMode = false;
    m_workspaceStack->setCurrentWidget(m_styleLibrary);
    m_styleLibrary->reload();
    findChild<QToolButton*>("libraryButton")->setChecked(false);
    findChild<QToolButton*>("styleLibraryButton")->setChecked(true);
    updateWorkspaceActions();
    updateAdaptiveLayout();
    updateSky();
}

bool MainWindow::showNotes()
{
    if (m_workspaceStack->currentIndex() == 0) return true;
    if (!homeActive() && m_styleLibrary && !m_styleLibrary->prepareToLeave()) {
        findChild<QToolButton*>("libraryButton")->setChecked(false);
        return false;
    }
    m_workspaceStack->setCurrentIndex(0);
    m_focusMode = false;
    findChild<QToolButton*>("libraryButton")->setChecked(true);
    findChild<QToolButton*>("styleLibraryButton")->setChecked(false);
    updateWorkspaceActions();
    updateAdaptiveLayout();
    updateSky();
    return true;
}

void MainWindow::updateWorkspaceActions()
{
    const bool notes = m_workspaceStack->currentIndex() == 0;
    for (auto* action : findChildren<QAction*>())
        if (action->property("noteWorkspaceAction").toBool()) action->setEnabled(notes);
    updateDocumentInfo();
}

#include "MainWindow.h"
#include "CommandPalette.h"
#include "HomeView.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "NotebookTree.h"
#include "SkyPaint.h"

#include <QAction>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <functional>

bool MainWindow::homeActive() const { return m_home && m_workspaceStack->currentWidget() == m_home; }

void MainWindow::showHome()
{
    if (homeActive() || !m_workspaceStack) { updateSky(); return; }
    if (!saveCurrentNote() || !showNotes()) { updateSky(); return; }
    if (m_graphActive) {
        leaveStarMap();
        refreshNotes(m_currentNoteId, NotebookTree::Refresh::Preserve);
    }
    if (!m_home) {
        m_home = new HomeView(m_workspaceStack);
        m_workspaceStack->addWidget(m_home);
        connect(m_home, &HomeView::openNote, this, &MainWindow::openNoteById);
        connect(m_home, &HomeView::createNote, this, &MainWindow::createNote);
        connect(m_home, &HomeView::createSticky, this, &MainWindow::summonSticky);
        connect(m_home, &HomeView::latitudeRequested, this, &MainWindow::chooseLatitude);
        connect(m_home, &HomeView::todoToggled, this, [this](qint64 id, bool done) {
            QString error;
            m_togglingHomeTodo = true;
            if (!m_database->updateTodoDone(id, done, &error)) setStatusMessage(error, true);
            refreshTodos();
            m_togglingHomeTodo = false;
        });
    }
    m_focusMode = false;
    refreshHome();
    m_workspaceStack->setCurrentWidget(m_home);
    findChild<QToolButton*>("libraryButton")->setChecked(false);
    updateWorkspaceActions();
    updateAdaptiveLayout();
    updateSky();
    m_home->setFocus();
    m_home->turnSky();
}

void MainWindow::refreshHome()
{
    // A ticked task stays in place until the page is opened again.
    if (!m_home || m_togglingHomeTodo) return;
    const auto notes = m_database->listNoteSummaries();
    QHash<qint64, QString> folders;
    for (const auto& note : notes)
        if (note.folderId > 0 && !folders.contains(note.folderId))
            folders.insert(note.folderId, m_noteList->folderPath(note.folderId));
    m_home->setContent(notes, folders, m_database->listTodos());
}

void MainWindow::chooseLatitude()
{
    bool ok = false;
    const auto text = NocturneDialogs::getText(this, QStringLiteral("观测纬度"),
        QStringLiteral("你所在地的纬度，-65 到 65；南纬写负数。例如北京 40，上海 31，广州 23。"),
        QLineEdit::Normal, QString::number(qRound(Sky::observer().latitude)), &ok);
    if (!ok) return;
    const double value = text.trimmed().toDouble(&ok);
    if (!ok || value < -65 || value > 65) {
        NocturneDialogs::information(this, QStringLiteral("观测纬度"), QStringLiteral("请输入 -65 到 65 之间的数字，纬度没有改变。"));
        return;
    }
    Sky::setLatitude(value);
    if (m_home) m_home->refreshSky();
    updateSky();
}

void MainWindow::updateSky()
{
    if (!m_skyButton) return;
    const auto place = Sky::observer();
    const auto moon = Sky::moon(Sky::night(QDateTime::currentDateTime(), place).moment);
    const qreal dpr = devicePixelRatioF();
    QPixmap face(QSize(20, 20) * dpr);
    face.setDevicePixelRatio(dpr);
    face.fill(Qt::transparent);
    QPainter p(&face);
    NocturneUi::paintMoon(p, QPointF(10, 10), 8, moon.elongation, place.latitude < 0);
    p.end();
    m_skyButton->setIcon(face);
    m_skyButton->setText(Sky::phaseName(moon.elongation));
    m_skyButton->setChecked(homeActive());
    m_homeButton->setChecked(homeActive());
    m_homeButton->update();
    if (centralWidget()) centralWidget()->update();
}

void MainWindow::showCommandPalette()
{
    using namespace NocturneUi;
    QList<PaletteEntry> commands;
    QSet<QString> seen;
    static const QRegularExpression mnemonic("\\(&.\\)|&");
    std::function<void(QMenu*, const QString&)> collect = [&](QMenu* menu, const QString& path) {
        for (auto* action : menu->actions()) {
            if (action->isSeparator() || !action->isVisible() || !action->isEnabled()) continue;
            const auto text = QString(action->text()).remove(mnemonic);
            if (auto* child = action->menu()) { collect(child, path.isEmpty() ? text : path + QStringLiteral(" · ") + text); continue; }
            if (action->objectName() == "commandPaletteAction" || seen.contains(text)) continue;
            seen.insert(text);
            commands.append({text, action->isCheckable() && action->isChecked() ? path + QStringLiteral("，当前") : path,
                             action->shortcut().toString(QKeySequence::NativeText),
                             icon(static_cast<Glyph>(action->property("glyph").isValid() ? action->property("glyph").toInt() : int(Glyph::Command))),
                             [guard = QPointer<QAction>(action)] { if (guard) guard->trigger(); }});
        }
    };
    for (auto* action : m_appMenuBar->actions())
        if (action->menu()) collect(action->menu(), QString(action->text()).remove(mnemonic));
    collect(m_settingsButton->menu(), QStringLiteral("设置"));

    auto notes = [this](const QString& text) {
        QList<PaletteEntry> found;
        const auto matches = m_database->listNoteSummaries(text);
        const int limit = text.isEmpty() ? 5 : 8;
        for (const auto& note : matches) {
            if (found.size() >= limit) break;
            found.append({note.title.trimmed().isEmpty() ? QStringLiteral("无标题笔记") : note.title.simplified(),
                          m_noteList->folderPath(note.folderId), {}, icon(Glyph::Notebook),
                          [this, id = note.id] { openNoteById(id); }});
        }
        if (!text.isEmpty() && matches.size() > limit)
            found.append({QStringLiteral("在目录中查看全部 %1 篇").arg(matches.size()), {}, "Ctrl+K", icon(Glyph::Search),
                          [this, text] { revealSearch(); m_searchEdit->setText(text); }});
        return found;
    };
    CommandPalette palette(std::move(commands), notes, this);
    if (palette.exec() == QDialog::Accepted && palette.chosen())
        QTimer::singleShot(0, this, palette.chosen());
}

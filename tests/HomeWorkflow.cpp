#include "CommandPalette.h"
#include "Database.h"
#include "DepthRuler.h"
#include "HomeView.h"
#include "Appearance.h"
#include "MainWindow.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "QuickPanel.h"
#include "Sky.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QScrollBar>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <iostream>

// Tonight, the command panel, the heading ruler and user palettes.
bool runHomeTests(Database& db, const QString& output)
{
    bool ok = true;
    auto check = [&](bool pass, const char* message) {
        if (!pass) std::cerr << "FAIL HOME: " << message << '\n';
        ok &= pass;
        return pass;
    };
    auto settle = [](int ms = 0) { QApplication::processEvents(); if (ms) QTest::qWait(ms); };
    auto frame = [&](QWidget* widget, const QString& file) {
        settle();
        check(widget->grab().save(QDir(output).filePath(file + ".png")), "evidence saved");
    };
    QSettings settings;
    settings.setValue("appearance/theme", "night");
    settings.setValue("appearance/skyLatitude", 31);
    const auto journal = db.createFolder("航行日记"), ideas = db.createFolder("灵感手册");
    const QStringList titles{"旧码头的灯", "给海图补一枚图例", "读《瓦尔登湖》", "周末的海风", "从灯塔寄出的信", "风停在十点半",
                             "第三次靠岸", "夜班渡轮时刻", "如何辨认大陵五", "缆绳与绳结", "雾里的号角"};
    const QList<int> daysAgo{0, 0, 1, 1, 1, 3, 6, 6, 11, 17, 24};
    QList<qint64> ids;
    for (int i = 0; i < titles.size(); ++i)
        ids.append(db.createNote(titles[i], "<p>晚风，潮汐，远方。</p>", "晚风，潮汐，远方。", nullptr, i % 2 ? ideas : journal));
    QString html = "<p>离开码头时，天边还剩一线蓝。</p>";
    for (int i = 1; i <= 7; ++i) {
        html += QStringLiteral("<h2>第 %1 段航程</h2>").arg(i);
        for (int n = 0; n < 4; ++n) html += "<p>风穿过缆绳，发出很低的嗡鸣。船舷下的水声近得像翻书，偶尔有一两声鸟叫，从看不见的地方落下来。</p>";
        html += "<h3>停靠时的记录</h3><p>岸上的光渐渐退远了。</p>";
    }
    QTextDocument text;
    text.setHtml(html);
    const auto longNote = db.createNote("月光下的航线", html, text.toPlainText(), nullptr, journal);
    {
        auto raw = QSqlDatabase::addDatabase("QSQLITE", "home-dates");
        raw.setDatabaseName(QDir(db.dataDirectory()).filePath("notebook.sqlite3"));
        if (check(raw.open(), "sample dates can be spread out")) {
            QSqlQuery query(raw);
            query.prepare("UPDATE notes SET updated_at=?, created_at=? WHERE id=?");
            for (int i = 0; i < ids.size(); ++i) {
                const auto at = QDateTime::currentDateTimeUtc().addDays(-daysAgo[i]).addSecs(-60 * (i + 1)).toString(Qt::ISODateWithMs);
                query.addBindValue(at); query.addBindValue(at); query.addBindValue(ids[i]);
                check(query.exec(), "sample date written");
            }
        }
        raw.close();
    }
    QSqlDatabase::removeDatabase("home-dates");
    db.createTodo("整理今晚的照片");
    db.createTodo("补上手绘航线图");
    const auto done = db.createTodo("查阅潮汐时间");
    db.updateTodoDone(done, true);

    MainWindow w(&db);
    w.setProperty("suppressTrayNotifications", true);
    w.resize(1440, 900);
    w.show();
    w.activateWindow();
    settle();
    auto* stack = w.findChild<QStackedWidget*>("workspaceStack");
    auto* editor = w.findChild<NoteEditor*>("noteEditor");
    auto* tree = w.findChild<NotebookTree*>("noteList");
    tree->setCurrentRow(tree->rowForNote(longNote));
    settle(320);
    auto action = [&](const char* name) {
        auto* found = w.findChild<QAction*>(name);
        if (check(found != nullptr, name)) found->trigger();
        settle();
    };
    auto trigger = [&](const QString& name) { action(name.toUtf8().constData()); };

    // Heading ruler
    auto* ruler = w.findChild<DepthRuler*>("depthRuler");
    check(ruler && ruler->isVisible() && ruler->markCount() == 14, "long notes show every heading on the ruler");
    frame(&w, "ruler");
    if (ruler) {
        const int before = editor->verticalScrollBar()->value();
        QTest::mouseClick(ruler, Qt::LeftButton, {}, QPoint(ruler->width() - 14, ruler->height() * 7 / 10));
        settle();
        check(editor->verticalScrollBar()->value() > before + 200, "the ruler scrolls the page");
        check(editor->textCursor().block().blockFormat().headingLevel() > 0, "the ruler lands on a heading");
    }
    w.findChild<QToolButton*>("outlineButton")->click();
    settle(320);
    check(!ruler->isVisible(), "the outline replaces the ruler");
    w.findChild<QToolButton*>("outlineButton")->click();
    settle(320);
    check(ruler->isVisible(), "closing the outline brings the ruler back");
    const QString original = editor->toHtml();

    // Tonight
    check(!w.findChild<HomeView*>("homeView"), "tonight is built only when asked for");
    action("homeAction");
    auto* home = w.findChild<HomeView*>("homeView");
    if (!check(home && home->isVisible() && stack->currentWidget() == home, "tonight opens")) return false;
    check(!w.findChild<QAction*>("historyAction")->isEnabled(), "note commands wait while tonight is open");
    settle(1100);
    for (const auto& palette : QStringList{"night", "harbor", "moonlight", "starsea", "redlamp"}) {
        trigger("theme_" + palette);
        frame(&w, "home-" + palette);
    }
    trigger("theme_night");
    for (const auto& size : {QSize(960, 660), QSize(920, 600)}) {
        w.resize(size);
        settle();
        check(w.size() == size, "tonight respects the smallest window");
        for (auto* child : home->findChildren<QWidget*>())
            if (child->isVisible())
                check(home->rect().contains(QRect(child->mapTo(home, QPoint()), child->size())), "tonight fits without scrolling");
        frame(&w, QStringLiteral("home-%1").arg(size.width()));
    }
    w.resize(1440, 900);
    settle();
    auto rows = [&](bool todo) {
        QList<QAbstractButton*> found;
        for (auto* row : home->findChildren<QAbstractButton*>("homeRow"))
            if (row->isVisible() && row->isCheckable() == todo) found.append(row);
        return found;
    };
    check(rows(false).size() == 5 && rows(true).size() == 2, "recent notes and open tasks are listed");
    if (!rows(true).isEmpty()) {
        const auto title = rows(true).first()->text();
        rows(true).first()->click();
        settle();
        bool saved = false;
        for (const auto& todo : db.listTodos()) saved |= todo.text == title && todo.done;
        check(saved && rows(true).size() == 2, "ticking a task saves it and keeps it in place");
        rows(true).first()->click();
        settle();
    }
    if (!rows(false).isEmpty()) {
        const auto title = rows(false).at(1)->text();
        rows(false).at(1)->click();
        settle();
        check(stack->currentIndex() == 0 && w.findChild<QLineEdit*>("titleEdit")->text() == title, "a recent note opens in one click");
    }
    tree->setCurrentRow(tree->rowForNote(longNote));
    settle();
    check(editor->toHtml() == original, "visiting tonight never changes the note");
    w.findChild<QToolButton*>("skyButton")->click();
    settle();
    check(home->isVisible() && w.findChild<QToolButton*>("skyButton")->isChecked(), "the title bar moon leads to tonight");
    QTest::keyClick(home, Qt::Key_Escape);
    settle();
    check(stack->currentIndex() == 0 && !w.findChild<QToolButton*>("skyButton")->isChecked(), "Escape returns to the note");
    check(ruler->isVisible(), "the ruler is there as soon as the note returns");
    action("homeAction");
    QTest::keyClick(home, Qt::Key_K, Qt::ControlModifier);
    settle();
    check(stack->currentIndex() == 0 && w.findChild<QLineEdit*>("searchEdit")->hasFocus(), "Ctrl+K searches from tonight");

    // Command panel
    auto palette = [&](const std::function<void(CommandPalette*, QLineEdit*, QListWidget*)>& drive) {
        bool visited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* panel = w.findChild<CommandPalette*>("commandPalette");
            if (!check(panel && panel->isVisible(), "command panel opens")) return;
            visited = true;
            drive(panel, panel->findChild<QLineEdit*>("commandInput"), panel->findChild<QListWidget*>("commandList"));
            if (panel->isVisible()) panel->reject();
        });
        w.findChild<QToolButton*>("commandField")->click();
        settle(20);
        check(visited, "command panel driven");
    };
    palette([&](CommandPalette* panel, QLineEdit* input, QListWidget* list) {
        check(list->count() > 40, "every menu command is available");
        check(list->item(0)->text() == "月光下的航线", "recent notes come first");
        frame(panel, "palette");
        frame(&w, "palette-window");
        input->setText("专注");
        frame(panel, "palette-search");
        check(list->currentItem() && list->currentItem()->text() == QStringLiteral("专注写作"), "typing finds a command by name");
        QTest::keyClick(input, Qt::Key_Return);
    });
    check(!w.findChild<QWidget*>("documentHeader")->isVisible(), "the chosen command runs");
    frame(&w, "focus");
    w.findChild<QAction*>("focusAction")->trigger();
    settle();
    palette([&](CommandPalette*, QLineEdit* input, QListWidget* list) {
        input->setText("大陵五");
        check(list->count() == 1, "note titles are searched");
        QTest::keyClick(input, Qt::Key_Down);
        QTest::keyClick(input, Qt::Key_Return);
    });
    check(w.findChild<QLineEdit*>("titleEdit")->text() == "如何辨认大陵五", "the chosen note opens");
    palette([&](CommandPalette*, QLineEdit* input, QListWidget* list) {
        input->setText("zzqqxx");
        QTest::keyClick(input, Qt::Key_Return);
        check(list->count() == 1 && !(list->item(0)->flags() & Qt::ItemIsEnabled), "no match is stated and cannot run");
    });

    // The helm's panel
    auto* helm = w.findChild<QToolButton*>("settingsButton");
    helm->click();
    settle(620);
    auto* quick = w.findChild<QuickPanel*>("quickPanel");
    if (!check(quick && quick->isVisible(), "the helm opens its panel")) return false;
    auto piece = [&](const QString& name) {
        auto* found = quick->findChild<QAbstractButton*>(name);
        check(found && found->isVisible(), "a panel control is present");
        return found;
    };
    check(piece("quickRow_manualBackupAction")->accessibleDescription() == "还没有备份", "a missing backup is stated");
    check(piece("quickRow_storageSettingsAction")->accessibleDescription() == QDir::toNativeSeparators(db.dataDirectory()),
          "the panel names the folder in use");
    for (auto* child : quick->findChildren<QAbstractButton*>())
        if (child->isVisible())
            check(quick->rect().contains(QRect(child->mapTo(quick, QPoint()), child->size())), "panel controls stay inside");
    for (const auto& id : QStringList{"harbor", "moonlight", "starsea", "redlamp", "night"}) {
        piece("quickPalette_" + id)->click();
        settle();
        check(NocturneUi::theme().id == id && quick->isVisible(), "palettes change while the panel stays open");
        frame(quick, "quick-" + id);
    }
    piece("quickLayout_reading")->click();
    settle();
    check(NocturneUi::profile().id == "reading" && quick->isVisible(), "layouts change while the panel stays open");
    piece("quickLayout_voyage")->click();
    piece("quickPalette_night")->setFocus(Qt::TabFocusReason);
    QTest::keyClick(quick, Qt::Key_Down);
    check(quick->focusWidget() && quick->focusWidget()->objectName() == "quickPalette_harbor", "arrow keys walk the panel");
    piece("quickRow_focusAction")->click();
    settle();
    check(!quick->isVisible() && !w.findChild<QWidget*>("documentHeader")->isVisible(), "a setting closes the panel and runs");
    action("focusAction");
    w.findChild<QToolButton*>("themeButton")->click();
    settle(620);
    check(quick->isVisible() && !quick->findChild<QAbstractButton*>("quickRow_focusAction"), "the palette button shows looks only");
    frame(quick, "quick-looks");
    quick->close();
    {
        // Stills for the manual use invented state, never this machine's folders.
        auto named = [&](const char* name) { return w.findChild<QAction*>(name); };
        QList<QAction*> palettes, layouts;
        for (const auto& palette : NocturneUi::availableThemes()) palettes.append(named(("theme_" + palette.id).toUtf8()));
        for (const auto& id : NocturneUi::layoutIds()) layouts.append(named(("layout_" + id).toUtf8()));
        using NocturneUi::Glyph;
        const QList<QuickRow> sample{{named("focusAction"), Glyph::Focus, "F11"},
            {named("hotkeySettingsAction"), Glyph::Key, "Ctrl+Alt+N"},
            {named("manualBackupAction"), Glyph::Archive, "今天 09:12", named("openBackupDirectoryAction")},
            {named("storageSpaceAction"), Glyph::Drive, "占用与压缩"},
            {named("storageSettingsAction"), Glyph::Directory, "D:\\我的笔记"}};
        for (const auto& id : {"night", "moonlight"}) {
            trigger(QStringLiteral("theme_") + id);
            QuickPanel still(&w);
            still.setContent("资料已备份", "今天 09:12　盈凸月", palettes, layouts, sample,
                             {named("appearanceSettingsAction"), named("commandPaletteAction")});
            still.openBeside(helm);
            settle(620);
            frame(&still, QStringLiteral("manual-quick-") + id);
        }
        trigger("theme_night");
    }
    {
        auto* bar = w.findChild<QMenuBar*>();
        for (auto* entry : bar->actions()) {
            entry->menu()->ensurePolished();
            entry->menu()->resize(entry->menu()->sizeHint());
            entry->menu()->grab().save(QDir(output).filePath("menu-" + QString::number(bar->actions().indexOf(entry)) + ".png"));
            for (auto* command : entry->menu()->actions())
                check(command->isSeparator() || !command->isEnabled() || command->isCheckable() || !command->icon().isNull(),
                      "every menu command has a glyph");
        }
    }

    // Pages that were never named are told apart by their first words.
    {
        NoteSummary plain;
        plain.title = "新笔记";
        plain.excerpt = "潮水退去以后，滩涂上留下一串脚印";
        check(noteLabel(plain) == "新笔记：潮水退去以后，滩涂上留下一串脚印", "an unnamed page shows how it begins");
        plain.title = "潮汐表";
        check(noteLabel(plain) == "潮汐表" && openingWords(plain).isEmpty(), "a named page keeps its name alone");
    }

    // User palettes
    QString error;
    NocturneUi::setTheme("starsea");
    const auto path = NocturneUi::writeThemeTemplate(db.dataDirectory(), NocturneUi::theme(), &error);
    NocturneUi::setTheme("night");
    check(!path.isEmpty() && error.isEmpty(), "a palette file is created");
    auto files = NocturneUi::readThemeFiles(db.dataDirectory());
    check(files.themes.size() == 1 && files.problems.isEmpty() && files.themes.first().id == "file-my-theme-1"
              && files.themes.first().glow.name().toUpper() == "#3C2C80", "a fresh template loads and keeps its base colours");
    auto write = [&](const QString& name, const QByteArray& body) {
        QFile file(QDir(NocturneUi::themeDirectory(db.dataDirectory())).filePath(name));
        check(file.open(QIODevice::WriteOnly) && file.write(body) == body.size(), "palette sample written");
    };
    write("dusk.json", R"({"name":"暮色","base":"night","colors":{"accent":"#E98BB0","glow":"#5A2A48"}})");
    write("broken.json", "{");
    write("dim.json", R"({"name":"看不清","colors":{"text":"#20262f","paper":"#121823"}})");
    write("typo.json", R"({"name":"错字","colors":{"accent":"blurple"}})");
    files = NocturneUi::readThemeFiles(db.dataDirectory());
    check(files.themes.size() == 2 && files.problems.size() == 3, "unusable palettes are refused with a reason");
    settings.setValue("appearance/theme", "file-dusk");
    w.close();
    {
        MainWindow again(&db);
        again.setProperty("suppressTrayNotifications", true);
        again.resize(1440, 900);
        again.show();
        settle();
        check(NocturneUi::theme().id == "file-dusk" && again.findChild<QAction*>("theme_file-dusk"), "a user palette survives reopening");
        frame(&again, "custom-palette");
        again.findChild<QAction*>("theme_night")->trigger();
        settings.setValue("home/openAtLaunch", true);
    }
    {
        MainWindow third(&db);
        third.setProperty("suppressTrayNotifications", true);
        third.show();
        settle(20);
        auto* page = third.findChild<HomeView*>("homeView");
        check(page && page->isVisible(), "tonight can greet each launch");
    }
    std::cerr << (ok ? "PASS" : "FAIL") << ": home, commands, ruler and palettes\n";
    return ok;
}

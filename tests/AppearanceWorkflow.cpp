#include "Database.h"
#include "MainWindow.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"
#include "NotebookTree.h"

#include <QAction>
#include <QApplication>
#include <QAbstractButton>
#include <QDialog>
#include <QDir>
#include <QLabel>
#include <QKeyEvent>
#include <QLayout>
#include <QLineEdit>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <iostream>

bool runAppearanceTests(Database& db, const QString& output)
{
    bool ok = true;
    auto check = [&](bool pass, const char* message) {
        if (!pass) std::cerr << "FAIL APPEARANCE: " << message << '\n';
        ok &= pass;
        return pass;
    };
    auto frame = [&](QWidget* widget, const QString& file) {
        QApplication::processEvents();
        check(widget->grab().save(QDir(output).filePath(file + ".png")), "appearance evidence saved");
    };
    QSettings settings;
    settings.setValue("appearance/theme", "night");
    const auto journal = db.createFolder("航行日记");
    const auto reading = db.createFolder("阅读摘记");
    const auto ideas = db.createFolder("灵感手册");
    db.createNote("读《瓦尔登湖》", "<p>记下湖畔的清晨。</p>", "记下湖畔的清晨。", nullptr, reading);
    const auto other = db.createNote("旧码头的灯", "<p>短篇故事的开头。</p>", "短篇故事的开头。", nullptr, ideas);
    for (const auto& title : QStringList{"周末的海风", "从灯塔寄出的信", "风停在十点半"})
        db.createNote(title, "<p>晚风，潮汐，远方。</p>", "晚风，潮汐，远方。", nullptr, journal);
    const QString html = QStringLiteral(
        "<p>离开码头时，天边还剩一线蓝。等船绕过南边的岬角，月亮已经升到了桅杆上方。</p>"
        "<p>我把手表摘下来，放进口袋。今晚想用灯塔计时。</p>"
        "<h2>沿途记下的声音</h2>"
        "<p>风穿过缆绳，发出很低的嗡鸣。船舷下的水声近得像翻书，偶尔有一两声鸟叫，从看不见的地方落下来。</p>"
        "<p>岸上的光渐渐退远了。回头看，只有来时的航线还在水面上亮着。</p>");
    QTextDocument text;
    text.setHtml(html);
    const auto id = db.createNote("月光下的航线", html, text.toPlainText(), nullptr, journal);
    db.createTodo("整理今晚的照片");
    db.createTodo("补上手绘航线图");
    const auto done = db.createTodo("查阅潮汐时间");
    db.updateTodoDone(done, true);
    auto before = db.note(id);
    if (!check(before.has_value(), "sample note exists")) return false;
    {
        MainWindow w(&db);
        w.setProperty("suppressTrayNotifications", true);
        w.resize(1440,900); w.show(); w.activateWindow();
        QApplication::processEvents();
        auto* editor = w.findChild<NoteEditor*>("noteEditor");
        auto* tree = w.findChild<NotebookTree*>("noteList");
        auto* nav = w.findChild<QWidget*>("navigation");
        auto* toolbar = w.findChild<QWidget*>("formatBar");
        auto* column = w.findChild<QWidget*>("writingColumn");
        auto* open = w.findChild<QAction*>("appearanceSettingsAction");
        auto* appearanceButton = w.findChild<QToolButton*>("appearanceButton");
        auto* navSwitch = w.findChild<QToolButton*>("showNavigationButton");
        auto* tools = w.findChild<QToolButton*>("toggleFormatButton");
        auto* tasks = w.findChild<QWidget*>("todoPane");
        if (!check(open && appearanceButton && navSwitch && tools, "custom layout, directory and formatting controls exist"))
            return false;
        tree->setCurrentRow(tree->rowForNote(other));
        tree->setCurrentRow(tree->rowForNote(id));
        QApplication::processEvents();
        const QString original = editor->toHtml();
        const auto selection = editor->document()->find(QStringLiteral("今晚想用灯塔计时"));
        editor->setTextCursor(selection);
        editor->setFocus();
        auto select = [&](const QString& key) {
            auto* action = w.findChild<QAction*>(key);
            if (check(action != nullptr,"menu action exists")) action->trigger();
            QApplication::processEvents();
        };
        auto y = [&](QWidget* widget) {return widget->mapTo(&w,QPoint()).y();};
        auto verify = [&] {
            auto current = db.note(id);
            check(current && before->html == current->html && before->bodyRevision == current->bodyRevision,
                  "layout changes cannot rewrite the saved note");
            check(!selection.isNull() && editor->textCursor().selectedText() == selection.selectedText()
                      && original == editor->toHtml(), "layout keeps selection and document");
        };
        auto fit = [&](int maxWidth) {
            QApplication::processEvents();
            auto* header = w.findChild<QWidget*>("documentHeader");
            check(w.width() <= maxWidth && editor->isVisible() && editor->width() >= 320,
                  "compact windows keep a usable writing column");
            check(!toolbar->isVisible() || toolbar->childrenRect().right() < toolbar->width(),
                  "format controls fit at narrow size");
            check(header->childrenRect().right() < header->width(), "header fits at narrow size");
            check(!nav->isVisible() || tree->height() >= 100, "usable tree on a short display");
            check(!nav->isVisible() || nav->childrenRect().right() < nav->width(), "directory actions fit");
        };
        for (const auto& scene : QStringList{"voyage","reading","desk"}) {
            select("layout_" + scene);
            if (scene == "voyage")
                check(nav->isVisible() && toolbar->isVisible() && y(toolbar) > y(editor),
                      "voyage keeps the writing tools below the page");
            if (scene == "reading")
                check(!nav->isVisible() && !toolbar->isVisible() && !tasks->isVisible()
                          && column->width() <= 820, "reading opens with a centered narrow page");
            if (scene == "desk")
                check(nav->isVisible() && toolbar->isVisible() && y(toolbar) < y(editor),
                      "desk has top editing tools");
            for (const auto& palette : QStringList{"night","moonlight","harbor","starsea"}) {
                select("theme_" + palette);
                verify();
                frame(&w,scene + "-" + palette);
            }
            select("theme_night");
            w.resize(960,660);
            fit(960);
            frame(&w,scene + "-compact");
            w.resize(920,600);
            auto* filters = nav->findChild<QToolButton*>("catalogFilterToggle");
            if (nav->isVisible()) filters->click();
            fit(920);
            check(w.height() == 600, "minimum height respected");
            if (nav->isVisible()) filters->click();
            w.resize(1440,900);
        }
        select("layout_reading");
        auto press = [&](int key, Qt::KeyboardModifiers modifiers = {}) {
            if (!check(QApplication::focusWidget()!=nullptr,"keyboard focus is available")) return;
            QKeyEvent down(QEvent::KeyPress,key,modifiers);
            QApplication::sendEvent(QApplication::focusWidget(),&down);
            QKeyEvent up(QEvent::KeyRelease,key,modifiers);
            if (auto* focus = QApplication::focusWidget()) QApplication::sendEvent(focus,&up);
            QApplication::processEvents();
        };
        editor->setFocus();
        press(Qt::Key_K,Qt::ControlModifier);
        auto* search = w.findChild<QLineEdit*>("searchEdit");
        check(nav->isVisible() && search->hasFocus(),"Ctrl+K temporarily reveals navigation in reading");
        press(Qt::Key_Escape);
        check(!nav->isVisible() && editor->hasFocus(),"Escape returns to the reading column");
        navSwitch->click(); tools->click();
        QApplication::processEvents();
        check(nav->isVisible() && toolbar->isVisible(),"reader can bring back both tool areas");
        navSwitch->click(); tools->click();
        select("layout_voyage");
        check(toolbar->isVisible() && nav->isVisible(),"per-layout tools remain independent");
        auto dialog = [&](bool commit, bool reset) {
            bool visited = false;
            QTimer::singleShot(0,&w,[&] {
                auto* box = w.findChild<QDialog*>("appearanceDialog");
                if (!check(box && box->isVisible(), "appearance dialog is open")) return;
                visited = true;
                if (!commit && !reset) frame(box,"appearance");
                for (auto* swatch : box->findChildren<QAbstractButton*>()) {
                    if (swatch->objectName().startsWith("swatch_"))
                        check(swatch->width() >= 98, "swatches fit the name and selected marker");
                }
                auto click = [&](const QString& key) {
                    auto* btn = box->findChild<QAbstractButton*>(key);
                    if (check(btn != nullptr, "customization button present")) btn->click();
                };
                if (!reset) {
                    click("design_desk");
                    click("swatch_harbor");
                    auto* width = box->findChild<QSlider*>("writingWidth");
                    auto* directory = box->findChild<QSlider*>("navigationWidth");
                    if (check(width && directory, "custom widths available")) {
                        width->setValue(740);
                        directory->setValue(310);
                    }
                    click("serifTitles");
                    auto* intensity = box->findChild<QSlider*>("landscapeIntensity");
                    if (check(intensity != nullptr,"can adjust scenery")) {
                        intensity->setValue(80);
                        QApplication::processEvents();
                        check(nav->layout()->contentsMargins().bottom()>80,"scenery can be enabled in desk mode");
                        intensity->setValue(0);
                        check(nav->layout()->contentsMargins().bottom()<20,"turning scenery off frees space");
                    }
                    check(column->maximumWidth()==740 && nav->width()==310 && NocturneUi::theme().id=="harbor",
                          "draft is visible in the actual window");
                    check(settings.value("appearance/theme")=="night", "preview never commits preferences early");
                } else {
                    click("resetDesign");
                    check(column->maximumWidth()!=740,"current profile defaults return");
                }
                if (!commit && !reset) frame(box, "appearance-desk");
                if (commit && box->findChild<QAbstractButton*>("saveDesign")) click("saveDesign");
                else if (reset) box->reject();
                else {
                    QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
                    QApplication::sendEvent(box,&esc);
                    if (!check(!box->isVisible(),"Escape dismisses the appearance preview")) box->reject();
                }
            });
            if (reset) open->trigger();
            else if (commit) appearanceButton->click();
            else {
                editor->setFocus();
                press(Qt::Key_Comma,Qt::ControlModifier);
            }
            QApplication::processEvents();
            check(visited, "appearance dialog driven");
        };
        dialog(false,false);
        check(NocturneUi::theme().id == "night" && nav->width()!=310 && y(toolbar)>y(editor),
              "cancel reverts visual changes");
        check(!settings.contains("appearance/layouts/desk/writingWidth"),
              "cancel also discards edits to an inactive layout");
        verify();
        dialog(true,false);
        verify();
        check(settings.value("appearance/layout")=="desk" && settings.value("appearance/theme")=="harbor",
              "custom layout saved");
        frame(&w,"custom-desk");
        dialog(false,true);
        check(column->maximumWidth()==740,"cancelling reset preserves custom settings");
        auto cursor=editor->textCursor();
        cursor.movePosition(QTextCursor::End);
        editor->setTextCursor(cursor);
        editor->insertPlainText("甲");
        select("layout_reading");
        select("theme_moonlight");
        check(editor->document()->isUndoAvailable(), "undo survives switching layout with unsaved work");
        editor->undo();
        check(editor->toPlainText()==before->plainText, "undo restores typed edit");
        select("layout_desk");
        select("theme_harbor");
    }
    {
        MainWindow restored(&db);
        restored.setProperty("suppressTrayNotifications",true);
        restored.resize(1440,900); restored.show();
        QApplication::processEvents();
        check(restored.findChild<QWidget*>("writingColumn")->maximumWidth()==740
            && restored.findChild<QWidget*>("navigation")->width()==310
            && NocturneUi::theme().id=="harbor","settings survive reopening");
    }
    std::cerr << (ok?"PASS":"FAIL") << ": appearance workflows\n";
    return ok;
}

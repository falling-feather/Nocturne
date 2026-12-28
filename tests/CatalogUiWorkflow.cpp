#include "MainWindow.h"
#include "MetadataStore.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "StarMapView.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidgetItemIterator>
#include <QWheelEvent>
#include <iostream>

namespace
{
void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
} // namespace
bool runStarMap3dTests(const QString &output);
bool runCatalogUiTests(Database &db, MainWindow &window, const QString &output)
{
    bool ok = runStarMap3dTests(output);
    auto check = [&](bool v, const char *text) {
        if (!v)
        {
            ok = false;
            std::cerr << "FAIL CATALOG: " << text << '\n';
        }
    };
    QString error;
    MetadataStore metadata(db);
    const auto a = db.createFolder(QStringLiteral("星序 · 演示项目"), &error),
               b = db.createFolder(QStringLiteral("夜航 · 完成样例"), &error),
               reference = db.createFolder(QStringLiteral("参考资料"), &error),
               empty = db.createFolder(QStringLiteral("空项目"), &error);
    metadata.setAttributes({ItemKind::Folder, a}, {WorkStage::InProgress, MaterialPurpose::OwnProject},
                           &error);
    metadata.setAttributes({ItemKind::Folder, b}, {WorkStage::Completed, MaterialPurpose::OwnProject},
                           &error);
    metadata.setAttributes({ItemKind::Folder, reference},
                           {WorkStage::Idea, MaterialPurpose::ReferenceMaterial}, &error);
    metadata.setAttributes({ItemKind::Folder, empty}, {WorkStage::Completed, MaterialPurpose::OwnProject},
                           &error);
    const auto n1 = db.createNote(QStringLiteral("交互设计"), "<p>Design content</p>", "Design content",
                                  &error, a),
               n2 = db.createNote(QStringLiteral("开发记录"), "<p>Development</p>", "Development", &error, a),
               done = db.createNote(QStringLiteral("已完成的阅读体验"), "<p>Reader</p>", "Reader", &error, b),
               ref = db.createNote(QStringLiteral("Reference Example"), "<p>Useful reference</p>",
                                   "Useful reference", &error, reference);
    {
        Database external;
        check(external.open(&error) && external.renameFolder(a, QStringLiteral("星序 · 演示项目"), &error),
              "external fixture update publishes a catalog change");
    }
    settle(1600);
    window.findChild<QPushButton *>("primaryButton")->click();
    auto *tree = window.findChild<NotebookTree *>("noteList");
    auto select = [&](qint64 id) {
        for (int i = 0; i < tree->count(); ++i)
            if (tree->item(i)->data(Qt::UserRole).toLongLong() == id)
            {
                tree->setCurrentRow(i);
                settle(30);
                return true;
            }
        return false;
    };
    check(select(n1), "fixture note opens through the directory");
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("itemMetadataDialog");
        check(dialog != nullptr, "property editor opens");
        if (!dialog)
            return;
        auto *stage = dialog->findChild<QComboBox *>("itemStageCombo");
        stage->setCurrentIndex(stage->findData("completed"));
        dialog->findChild<QPushButton *>("saveItemMetadataButton")->click();
    });
    window.findChild<QToolButton *>("itemMetadataButton")->click();
    check(db.note(n1)->metadata.stage == WorkStage::Completed && !db.note(n1)->metadata.purpose,
          "property UI saves a field override and retains purpose inheritance");
    window.findChild<QToolButton *>("stageCompleted")->click();
    check(tree->count() == 2, "one-click completed stage filters inherited and overridden notes");
    bool emptyVisible = false;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toLongLong() == empty && !(*it)->isHidden())
            emptyVisible = true;
    check(emptyVisible, "a matching empty project stays visible");
    auto *purpose = window.findChild<QComboBox *>("purposeFilter");
    purpose->setCurrentIndex(purpose->findData("reference_material"));
    check(tree->count() == 0, "stage and purpose combine by intersection");
    window.findChild<QToolButton *>("stageAll")->click();
    check(tree->count() == 1 && tree->item(0)->data(Qt::UserRole).toLongLong() == ref,
          "reference material purpose narrows the directory");
    purpose->setCurrentIndex(0);
    auto *graphButton = window.findChild<QToolButton *>("starMapButton");
    graphButton->click();
    settle(80);
    auto *graph = window.findChild<StarMapView *>("starMapView");
    check(graph && graph->nodeCount() >= 8, "star map uses the catalog summaries");
    auto *editor = window.findChild<NoteEditor *>("noteEditor");
    check(editor->document()->isEmpty(), "star map releases the hidden article document");
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("itemRelationsDialog");
        check(dialog != nullptr, "relation editor opens");
        if (!dialog)
            return;
        dialog->findChild<QLineEdit *>("relationSearch")->setText("Reference Example");
        auto *candidates = dialog->findChild<QListWidget *>("relationCandidates");
        check(candidates->count() == 1, "related target search narrows candidates");
        candidates->setCurrentRow(0);
        dialog->findChild<QPushButton *>("addRelationButton")->click();
        check(dialog->findChild<QListWidget *>("existingRelations")->count() == 1,
              "manual link is visible in the editor");
        dialog->findChild<QPushButton *>("closeRelationsButton")->click();
    });
    graph->relationsRequested({ItemKind::Note, n1});
    settle(60);
    check(graph->manualEdgeCount() == 1, "manual relation appears as a graph edge");
    graph->openRequested({ItemKind::Folder, empty});
    settle(30);
    check(graph->nodeCount() > 0 &&
              window.findChild<QComboBox *>("folderFilter")->currentData().toLongLong() == empty,
          "opening an empty project retains its scope node");
    window.findChild<QComboBox *>("folderFilter")->setCurrentIndex(0);
    settle(30);
    auto *canvas = graph->findChild<QWidget *>("starMapCanvas");
    const QPointF at = canvas->rect().center();
    const auto distance = QLineF(at, graph->viewportPosition({ItemKind::Folder, a})).length();
    QWheelEvent wheel(at, canvas->mapToGlobal(at.toPoint()), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &wheel);
    check(QLineF(at, graph->viewportPosition({ItemKind::Folder, a})).length() > distance,
          "mouse wheel zooms the native graph");
    auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(from), canvas->mapToGlobal(from), Qt::LeftButton,
                          Qt::LeftButton, modifiers);
        QApplication::sendEvent(canvas, &press);
        QMouseEvent move(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(to), Qt::NoButton,
                         Qt::LeftButton, modifiers);
        QApplication::sendEvent(canvas, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(to), canvas->mapToGlobal(to), Qt::LeftButton,
                            Qt::NoButton, modifiers);
        QApplication::sendEvent(canvas, &release);
    };
    const auto beforePan = graph->viewportPosition({ItemKind::Folder, a});
    drag({8, 8}, {48, 48}, Qt::ShiftModifier);
    check(QLineF(beforePan, graph->viewportPosition({ItemKind::Folder, a})).length() > 1,
          "shift dragging blank canvas pans the view");
    graph->findChild<QPushButton *>("starMapFitButton")->click();
    const auto beforeDrag = graph->viewportPosition({ItemKind::Folder, a});
    drag(beforeDrag, beforeDrag + QPoint(25, 15));
    check(graph->viewportPosition({ItemKind::Folder, a}) != beforeDrag,
          "dragging a star repositions its connected node");
    graph->findChild<QPushButton *>("starMapFitButton")->click();
    check(window.grab().save(QDir(output).filePath("Nocturne-catalog-star-map.png")),
          "native graph screenshot saves");
    window.showMinimized();
    settle(350);
    check(graph->nodeCount() == 0 && editor->document()->isEmpty(),
          "background releases the graph scene and article");
    window.showNormal();
    settle(150);
    check(graph->nodeCount() > 0 && editor->document()->isEmpty(), "wake restores only the graph");
    auto *workspaces = window.findChild<QStackedWidget *>("workspaceStack");
    auto *otherWorkspace = new QWidget(workspaces);
    workspaces->setCurrentIndex(workspaces->addWidget(otherWorkspace));
    check(graph->nodeCount() == 0, "leaving the visible workspace releases its scene");
    {
        Database external;
        check(external.open(&error) && external.renameFolder(a, QStringLiteral("星序 · 演示项目"), &error),
              "hidden graph fixture publishes an index notification");
    }
    settle(1600);
    check(graph->nodeCount() == 0, "an index notification cannot rebuild a hidden graph workspace");
    workspaces->setCurrentIndex(0);
    settle(100);
    check(graph->nodeCount() > 0, "returning to the workspace lazily restores its graph");
    workspaces->removeWidget(otherWorkspace);
    delete otherWorkspace;
    const auto point = graph->viewportPosition({ItemKind::Note, done});
    QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(point), canvas->mapToGlobal(point), Qt::LeftButton,
                    Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &dbl);
    settle(100);
    check(!graphButton->isChecked() && tree->currentItem() &&
              tree->currentItem()->data(Qt::UserRole).toLongLong() == done && !editor->document()->isEmpty(),
          "double-clicking a star opens its note in the editor");
    graphButton->click();
    settle(40);
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("itemRelationsDialog");
        if (!dialog)
        {
            check(false, "remove relation editor opens");
            return;
        }
        auto *list = dialog->findChild<QListWidget *>("existingRelations");
        list->setCurrentRow(0);
        dialog->findChild<QPushButton *>("removeRelationButton")->click();
        check(list->count() == 0, "individual link removes from the editor");
        dialog->findChild<QPushButton *>("closeRelationsButton")->click();
    });
    graph->relationsRequested({ItemKind::Note, n1});
    check(graph->manualEdgeCount() == 0, "removed relation leaves the graph");
    graphButton->click();
    check(select(n2), "inherited note remains available after leaving graph");
    check(window.grab().save(QDir(output).filePath("Nocturne-catalog-filters.png")),
          "directory attribute screenshot saves");
    window.findChild<QToolButton *>("stageCompleted")->click();
    graphButton->click();
    window.findChild<QPushButton *>("primaryButton")->click();
    check(!graphButton->isChecked() && tree->currentItem() &&
              tree->currentItem()->data(NocturneUi::NoteTitleRole).toString() == QStringLiteral("新笔记"),
          "creating from a filtered graph opens the new note instead of hiding it");
    check(window.findChild<QToolButton *>("stageAll")->isChecked(),
          "explicit creation clears incompatible attribute filters");
    std::cerr << (ok ? "PASS" : "FAIL") << ": catalog filters, property editing and star map\n";
    return ok;
}

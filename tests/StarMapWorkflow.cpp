#include "StarMapView.h"
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>

#include <psapi.h>
#endif

namespace
{
void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
class PaintCounter : public QObject
{
  public:
    int frames = 0;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Paint)
            ++frames;
        return false;
    }
};
double privateMiB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory),
                             sizeof(memory)))
        return memory.PrivateUsage / 1048576.0;
#endif
    return 0;
}
double cpuSeconds()
{
#ifdef Q_OS_WIN
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
        return (((quint64(kernel.dwHighDateTime) << 32) | kernel.dwLowDateTime) +
                ((quint64(user.dwHighDateTime) << 32) | user.dwLowDateTime)) /
               1e7;
#endif
    return 0;
}
} // namespace
bool runStarMap3dTests(const QString &output)
{
    bool ok = true;
    auto check = [&](bool value, const char *message) {
        if (!value)
        {
            ok = false;
            std::cerr << "FAIL STAR MAP: " << message << '\n';
        }
    };
    QList<FolderRecord> folders;
    QList<NoteSummary> notes;
    const auto stages = workStages();
    for (int i = 1; i <= 5; ++i)
    {
        FolderRecord folder;
        folder.id = i;
        folder.name = QStringList{QStringLiteral("夜航"), QStringLiteral("星序"), QStringLiteral("洛水无岸"),
                                  QStringLiteral("参考项目"), QStringLiteral("知识库")}[i - 1];
        folder.metadata = {stages[i - 1], MaterialPurpose::OwnProject};
        folders.append(folder);
        for (int j = 0; j < 8; ++j)
        {
            NoteSummary note;
            note.id = i * 100 + j;
            note.folderId = i;
            note.title = QStringList{QStringLiteral("项目指引"), QStringLiteral("设计思路"),
                                     QStringLiteral("交互探索"), QStringLiteral("开发记录"),
                                     QStringLiteral("视觉参考"), QStringLiteral("验收清单"),
                                     QStringLiteral("阅读笔记"), QStringLiteral("后续计划")}[j];
            notes.append(note);
        }
    }
    QList<ItemRelation> relations{{{ItemKind::Note, 101}, {ItemKind::Note, 201}},
                                  {{ItemKind::Note, 203}, {ItemKind::Note, 301}},
                                  {{ItemKind::Folder, 2}, {ItemKind::Folder, 4}}};
    StarMapView graph;
    graph.resize(1120, 720);
    graph.show();
    graph.setCatalog(folders, notes, relations, QStringLiteral("codex资料库 · 演示"));
    settle(850);
    auto *canvas = graph.findChild<QWidget *>("starMapCanvas");
    check(canvas != nullptr, "native canvas exists");
    if (!canvas)
        return false;
    auto *surface = canvas;
    PaintCounter paints;
    surface->installEventFilter(&paints);
    auto mouse = [&](QEvent::Type type, QPoint point, Qt::MouseButton button, Qt::MouseButtons buttons,
                     Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QMouseEvent event(type, QPointF(point), surface->mapToGlobal(point), button, buttons, modifiers);
        QApplication::sendEvent(surface, &event);
    };
    auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
    };
    auto fit = [&] {
        graph.findChild<QPushButton *>("starMapFitButton")->click();
        settle(30);
    };
    const ItemKey a{ItemKind::Folder, 1}, b{ItemKind::Folder, 3};
    const auto before = graph.viewportPosition(a) - graph.viewportPosition(b);
    drag({10, 10}, {95, 43});
    const auto after = graph.viewportPosition(a) - graph.viewportPosition(b);
    check(QLineF(before, after).length() > 3,
          "orbit changes relative projected geometry instead of translating a plane");
    fit();
    const auto panBefore = graph.viewportPosition(a);
    drag({10, 10}, {47, 33}, Qt::ShiftModifier);
    check(QLineF(graph.viewportPosition(a) - panBefore, QPoint(37, 23)).length() < 3,
          "shift drag pans without changing the spatial arrangement");
    fit();
    const auto center = surface->rect().center();
    const auto distance = QLineF(center, graph.viewportPosition(a)).length();
    QWheelEvent wheel(center, surface->mapToGlobal(center), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(surface, &wheel);
    check(QLineF(center, graph.viewportPosition(a)).length() > distance, "wheel changes perspective zoom");
    fit();
    auto point = graph.viewportPosition(a);
    mouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
    auto *animation = graph.findChild<QTimer *>("starMapAnimationTimer");
    check(animation && animation->isActive(), "click starts a bounded camera and pulse transition");
    settle(850);
    check(QLineF(center, graph.viewportPosition(a)).length() < 3,
          "focus settles the selected star at the viewport center");
    check(animation && !animation->isActive(), "motion timer stops after the transition");
    paints.frames = 0;
    const double idleCpu = cpuSeconds();
    settle(3000);
    const int idleFrames = paints.frames;
    const double idleCpuUsed = cpuSeconds() - idleCpu;
    check(idleFrames == 0, "a visible static graph schedules no further painting");
    auto *reduce = graph.findChild<QCheckBox *>("starMapReduceMotion");
    check(reduce != nullptr, "reduce motion option exists");
    if (reduce)
    {
        reduce->setChecked(true);
        fit();
        point = graph.viewportPosition(b);
        mouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
        check(!animation->isActive() && QLineF(center, graph.viewportPosition(b)).length() < 3,
              "reduced motion focuses immediately without a timer");
        reduce->setChecked(false);
    }
    fit();
    check(graph.grab().save(QDir(output).filePath("Nocturne-star-map-3d.png")),
          "three-dimensional graph screenshot saves");
    const QString frames = QDir(output).filePath("star-map-rotation");
    check(QDir().mkpath(frames), "rotation preview directory creates");
    mouse(QEvent::MouseButtonPress, {10, 10}, Qt::LeftButton, Qt::LeftButton);
    for (int frame = 0; frame < 32; ++frame)
    {
        mouse(QEvent::MouseMove, {10 + frame * 8, 10 + int(12 * std::sin(frame * .18))}, Qt::NoButton,
              Qt::LeftButton);
        check(graph.grab().save(QDir(frames).filePath(QString("%1.png").arg(frame, 2, 10, QChar('0')))),
              "native rotation frame saves");
    }
    mouse(QEvent::MouseButtonRelease, {258, 2}, Qt::LeftButton, Qt::NoButton);
    fit();
    point = graph.viewportPosition(a);
    mouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
    graph.hide();
    check(graph.nodeCount() == 0 && animation && !animation->isActive(),
          "hiding mid-transition releases data and stops animation");
    graph.setCatalog(folders, notes, relations, "hidden update");
    check(graph.nodeCount() == 0, "hidden updates cannot recreate the scene");
    graph.show();
    graph.setCatalog(folders, notes, relations, "restored");
    const auto stablePoint = graph.viewportPosition(a);
    graph.releaseScene();
    graph.setCatalog(folders, notes, relations, "rebuilt");
    check(graph.viewportPosition(a) == stablePoint,
          "identical data rebuilds deterministic spatial positions");
    auto reversedFolders = folders;
    auto reversedNotes = notes;
    std::reverse(reversedFolders.begin(), reversedFolders.end());
    std::reverse(reversedNotes.begin(), reversedNotes.end());
    graph.setCatalog(reversedFolders, reversedNotes, relations, "reordered input");
    check(graph.viewportPosition(a) == stablePoint, "query ordering cannot shuffle the same spatial catalog");
    const QList<FolderRecord> cycle{{91, 92, "cycle one"}, {92, 91, "cycle two"}};
    graph.setCatalog(cycle, {}, {}, "damaged hierarchy");
    check(graph.nodeCount() == 2 && surface->rect().contains(graph.viewportPosition({ItemKind::Folder, 91})),
          "a cyclic hierarchy is bounded and remains viewable");
    QList<NoteSummary> dense;
    for (int i = 0; i < 1000; ++i)
    {
        NoteSummary note;
        note.id = 10000 + i;
        note.folderId = i % 5 + 1;
        note.title = QStringLiteral("星点 %1").arg(i);
        dense.append(note);
    }
    const double coldMemory = privateMiB();
    QElapsedTimer build;
    build.start();
    graph.setCatalog(folders, dense, relations, "bounded dense graph");
    const qint64 buildMs = build.elapsed();
    check(graph.nodeCount() == 800, "dense data obeys the existing eight-hundred-node budget");
    settle(850);
    const double warmMemory = privateMiB();
    QElapsedTimer render;
    render.start();
    for (int frame = 0; frame < 12; ++frame)
        graph.grab();
    const double snapshotMeanMs = render.nsecsElapsed() / 12000000.0;
    check(graph.grab().save(QDir(output).filePath("Nocturne-star-map-dense.png")),
          "bounded dense screenshot saves");
    QList<ItemRelation> crowded;
    for (int i = 0; i < 102; ++i)
        for (int j = i + 1; j < 102; ++j)
            crowded.append(ItemRelation{{ItemKind::Note, 10000 + i}, {ItemKind::Note, 10000 + j}});
    graph.setCatalog(folders, dense, crowded, "bounded dense relations");
    check(graph.manualEdgeCount() == 3200 &&
              graph.findChild<QLabel *>("starMapSummary")->text().contains(QStringLiteral("部分连线隐藏")),
          "dense relations obey the four-thousand-edge budget with an explicit message");
    for (int cycle = 0; cycle < 20; ++cycle)
    {
        graph.hide();
        check(graph.nodeCount() == 0 && (!animation || !animation->isActive()),
              "each hide cycle releases the scene");
        graph.show();
        graph.setCatalog(folders, dense, {}, "wake cycle");
        QApplication::processEvents();
    }
    graph.hide();
    settle(100);
    const double endMemory = privateMiB();
    check(endMemory <= warmMemory + 16, "twenty dense wake cycles retain bounded private memory");
    QFile report(QDir(output).filePath("star-map-performance.json"));
    check(report.open(QIODevice::WriteOnly), "performance evidence opens");
    report.write(QJsonDocument(QJsonObject{{"nodeBudget", 800},
                                           {"inputNotes", 1000},
                                           {"denseBuildMs", buildMs},
                                           {"idlePaints", idleFrames},
                                           {"idleMs", 3000},
                                           {"idleCpuSeconds", idleCpuUsed},
                                           {"coldPrivateMiB", coldMemory},
                                           {"warmPrivateMiB", warmMemory},
                                           {"afterTwentyCyclesPrivateMiB", endMemory},
                                           {"denseSnapshotMeanMs", snapshotMeanMs},
                                           {"wakeCycles", 20}})
                     .toJson());
    surface->removeEventFilter(&paints);
    std::cerr << (ok ? "PASS" : "FAIL") << ": 3D star map interactions and resource lifecycle\n";
    return ok;
}

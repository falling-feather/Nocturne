#include "NocturneStyle.h"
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
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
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
        folder.name = QStringList{QStringLiteral("夜航"), QStringLiteral("潮汐表"), QStringLiteral("灯塔手记"),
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
    // The map is transparent around its sheet; give stills the hull it sits on in the app.
    auto still = [&](const QString &name) {
        QPixmap image(graph.size() * graph.devicePixelRatioF());
        image.setDevicePixelRatio(graph.devicePixelRatioF());
        image.fill(NocturneUi::theme().rail);
        graph.render(&image);
        return image.save(QDir(output).filePath(name));
    };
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
    check(still("Nocturne-star-map-3d.png"),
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
    check(still("Nocturne-star-map-dense.png"),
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
    // A library shaped like a real one: a few large groups, one deep family, many small ones, loose notes.
    {
        QList<FolderRecord> groups;
        QList<NoteSummary> pages;
        const QStringList names{QStringLiteral("codex资料库"), QStringLiteral("航行日记"), QStringLiteral("灵感手册"),
                                QStringLiteral("课程与考试"), QStringLiteral("项目航图"), QStringLiteral("读书"),
                                QStringLiteral("旅行"), QStringLiteral("菜谱"), QStringLiteral("收据与保修")};
        const QStringList inner{QStringLiteral("资料架"), QStringLiteral("项目指引"), QStringLiteral("夜航"),
                                QStringLiteral("潮汐表"), QStringLiteral("灯塔手记"), QStringLiteral("参考项目"),
                                QStringLiteral("前端风格"), QStringLiteral("设计规范"), QStringLiteral("会议记录"),
                                QStringLiteral("归档"), QStringLiteral("部署说明"), QStringLiteral("素材来源")};
        const QList<int> amounts{18, 64, 31, 40, 9, 22, 12, 6, 3};
        qint64 next = 5000;
        auto fill = [&](qint64 group, int amount) {
            for (int i = 0; i < amount; ++i)
            {
                NoteSummary page;
                page.id = next++;
                page.folderId = group;
                page.title = QStringList{QStringLiteral("潮汐与月相的关系"), QStringLiteral("旧码头的灯"), QStringLiteral("周末计划"),
                                         QStringLiteral("界面配色对照"), QStringLiteral("夜班渡轮时刻"), QStringLiteral("缆绳与绳结")}[i % 6];
                page.excerpt = QStringLiteral("离开码头时，天边还剩一线蓝。风穿过缆绳，发出很低的嗡鸣，船舷下的水声近得像翻书。");
                page.updatedAt = QDateTime::currentDateTimeUtc().addSecs(-3600 * i * 13);
                page.metadata.stage = workStages()[(i * 7 + group) % 5];
                pages.append(page);
            }
        };
        for (int i = 0; i < names.size(); ++i)
        {
            groups.append({i + 1, 0, names[i], i, {workStages()[i % 5], {}}});
            fill(i + 1, amounts[i]);
        }
        for (int i = 0; i < inner.size(); ++i)
        {
            groups.append({20 + i, i < 7 ? 1 : i < 10 ? 20 : 5, inner[i], i, {workStages()[(i + 2) % 5], {}}});
            fill(20 + i, 3 + i * 5 % 17);
        }
        fill(0, 26);
        const QList<ItemRelation> ties{{{ItemKind::Folder, 5}, {ItemKind::Folder, 22}},
                                       {{ItemKind::Note, 5003}, {ItemKind::Note, 5040}},
                                       {{ItemKind::Note, 5003}, {ItemKind::Folder, 3}}};
        graph.show();
        graph.setCatalog(groups, pages, ties, QStringLiteral("全部笔记"));
        settle(600);
        check(graph.nodeCount() == groups.size() + pages.size(), "every group and note has a star");
        for (int i = 0; i < groups.size(); ++i)
        {
            const auto at = graph.viewportPosition({ItemKind::Folder, groups[i].id});
            check(surface->rect().adjusted(20, 20, -20, -20).contains(at), "the opening view holds every group");
            for (int k = i + 1; k < groups.size(); ++k)
                check(QLineF(at, graph.viewportPosition({ItemKind::Folder, groups[k].id})).length() > 34,
                      "groups never pile onto each other");
        }
        check(still("Nocturne-star-map-library.png"), "library view saves");
        auto *card = graph.findChild<QWidget *>("starMapCard");
        auto *search = graph.findChild<QLineEdit *>("starMapSearch");
        auto *matches = graph.findChild<QLabel *>("starMapMatches");
        check(card && !card->isVisible() && search && matches, "nothing is described before a star is chosen");
        const ItemKey tied{ItemKind::Note, 5003}, family{ItemKind::Folder, 1};
        mouse(QEvent::MouseButtonPress, graph.viewportPosition(family), Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, graph.viewportPosition(family), Qt::LeftButton, Qt::NoButton);
        settle(850);
        check(card->isVisible() && card->findChild<QLabel *>("starCardTitle")->text() == names[0],
              "a chosen group is described beside the map");
        check(surface->rect().contains(card->geometry()), "the description stays on the map");
        check(still("Nocturne-star-map-group.png"), "group view saves");
        const ItemKey member{ItemKind::Folder, 20};
        const auto start = graph.viewportPosition(family), beside = graph.viewportPosition(member);
        drag(start, start + QPoint(40, 24));
        // Members at another depth travel a little more or less on screen.
        check(QLineF(graph.viewportPosition(member) - beside, graph.viewportPosition(family) - start).length() < 20 &&
                  QLineF(graph.viewportPosition(member), beside).length() > 25,
              "dragging a group carries its family");
        fit();
        check(!card->isVisible(), "the full view clears the choice");
        const auto palette = NocturneUi::theme().id;
        NocturneUi::setTheme("moonlight");
        qApp->setStyleSheet(NocturneUi::styleSheet());
        settle(40);
        check(still("Nocturne-star-map-moonlight.png"), "light view saves");
        NocturneUi::setTheme(palette);
        qApp->setStyleSheet(NocturneUi::styleSheet());
        search->setText(QStringLiteral("旧码头"));
        check(matches->text().contains(QStringLiteral("处")), "finding by name counts the stars");
        check(still("Nocturne-star-map-search.png"), "search view saves");
        QMetaObject::invokeMethod(search, "returnPressed");
        settle(850);
        check(card->isVisible() && card->findChild<QLabel *>("starCardTitle")->text() == QStringLiteral("旧码头的灯"),
              "Enter flies to a match");
        search->setText("zzqq");
        check(matches->text() == QStringLiteral("没有找到"), "an empty search says so");
        search->clear();
        graph.findChild<QToolButton *>("starStage_in_progress")->click();
        check(still("Nocturne-star-map-stage.png"), "stage view saves");
        graph.findChild<QToolButton *>("starStage_in_progress")->click();
        fit();
        mouse(QEvent::MouseButtonPress, graph.viewportPosition(tied), Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, graph.viewportPosition(tied), Qt::LeftButton, Qt::NoButton);
        settle(850);
        check(card->findChildren<QPushButton *>("starCardLink").size() == 2, "a note lists what it is tied to");
        check(still("Nocturne-star-map-note.png"), "note view saves");
        const auto held = graph.viewportPosition(tied);
        graph.setCatalog(groups, pages, ties, QStringLiteral("全部笔记"));
        check(card->isVisible() && QLineF(held, graph.viewportPosition(tied)).length() < 3,
              "editing from the map does not lose the reader's place");
        graph.resize(680, 520);
        settle(40);
        fit();
        check(still("Nocturne-star-map-small.png"), "small view saves");
        graph.hide();
    }
    surface->removeEventFilter(&paints);
    std::cerr << (ok ? "PASS" : "FAIL") << ": 3D star map interactions and resource lifecycle\n";
    return ok;
}

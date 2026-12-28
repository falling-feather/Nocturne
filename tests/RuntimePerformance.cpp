#include "Database.h"
#include "BackupManager.h"
#include "StorageSpace.h"
#include "WorkspaceStore.h"
#include "MainWindow.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "StickyNoteWindow.h"
#include <QApplication>
#include <QCheckBox>
#include <QImageWriter>
#include <QAction>
#include <QDialog>
#include <QDir>
#include <QSettings>
#include <QTextEdit>
#include <QToolButton>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTextImageFormat>
#include <QTimer>
#include <QUrl>
#include <iostream>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace {
void settle(int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); }
double privateMiB() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX value{};value.cb=sizeof(value);
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&value),sizeof(value)))return value.PrivateUsage/1048576.0;
#endif
    return 0;
}
double cpuSeconds() {
#ifdef Q_OS_WIN
    FILETIME created{},ended{},kernel{},user{};
    if(GetProcessTimes(GetCurrentProcess(),&created,&ended,&kernel,&user))
        return (((quint64(kernel.dwHighDateTime)<<32)|kernel.dwLowDateTime)+((quint64(user.dwHighDateTime)<<32)|user.dwLowDateTime))/1e7;
#endif
    return 0;
}
}
bool runRuntimePerformanceTests(Database& database, MainWindow& window, const QString& output)
{
    bool ok=true;
    auto check=[&](bool valid,const char* message){if(!valid){ok=false;std::cerr<<"FAIL PERFORMANCE: "<<message<<'\n';}};
    QTemporaryDir fixtures;
    const auto file=fixtures.filePath("large.png");
    {QImage image(6000,4000,QImage::Format_RGB32);image.fill(QColor("#286078"));check(image.save(file),"large image fixture saves");}
    auto bytes=[&]{QFile source(file);if(!source.open(QIODevice::ReadOnly))return QByteArray{};return QCryptographicHash::hash(source.readAll(),QCryptographicHash::Sha256);};
    const auto original=bytes();
    check(!original.isEmpty(), "large fixture is readable");
    const auto url=QUrl::fromLocalFile(file);
    NoteEditor sample;sample.resize(900,700);
    const auto moved=fixtures.filePath("moved.png");
    QTextImageFormat distant;
    distant.setName(url.toString());
    distant.setWidth(600);
    const auto layout = sample.intrinsicSize(sample.document(), 0, distant);
    check(layout.width() > 0 && qAbs(layout.width()/layout.height()-1.5)<0.002,
          "layout obtains image dimensions without rendering");
    check(QFile::rename(file, moved), "an image used for layout is not held open");
    check(!sample.document()->resource(QTextDocument::ImageResource,url).isValid(),
          "a layout-only image has not populated the pixel cache");
    check(QFile::rename(moved, file), "return fixture for rendering");
    sample.setHtml("<p><img width='600' src='"+url.toString()+"'></p>");
    auto image=qvariant_cast<QImage>(sample.document()->resource(QTextDocument::ImageResource,url));
    const auto decoded=image.size();
    check(decoded.width()<=4096 && decoded.height()<=4096,"local file decoding obeys the pixel limit before Qt default loading");
    if (sample.devicePixelRatioF() == 1)
        check(decoded.width() <= 2048, "an ordinary writing column does not retain a 4K image");
    check(qAbs(double(decoded.width())/decoded.height()-1.5)<0.002,"bounded decoding preserves aspect ratio");
    const auto key=image.cacheKey();image={};
    QFile::rename(file,moved);
    check(qvariant_cast<QImage>(sample.document()->resource(QTextDocument::ImageResource,url)).cacheKey()==key,"repaint reuses decoded data without reopening the file");
    sample.clear();
    check(!sample.document()->resource(QTextDocument::ImageResource,url).isValid(),"clearing a document releases its image cache");
    QFile::rename(moved,file);check(bytes()==original,"reading and scaling never modify image bytes");
    QString error;const auto id=database.createNote("performance fixture","<h2>Fixture</h2><img width='500' src='"+url.toString()+"'>","Fixture",&error);
    auto tree=window.findChild<NotebookTree*>("noteList");
    // Reuse the normal refresh path, then choose the fixture by its stored ID.
    // The new-note action refreshes summaries without importing user data.
    window.findChild<QPushButton*>("primaryButton")->click();
    for(int i=0;i<tree->count();++i)if(tree->item(i)->data(Qt::UserRole).toLongLong()==id){tree->setCurrentRow(i);break;}
    auto editor=window.findChild<NoteEditor*>("noteEditor");settle(80);
    double warmMemory=0,lastMemory=0,suspendedMemory=0;
    for(int cycle=0;cycle<20;++cycle){
        window.showMinimized();settle(280);
        check(editor->document()->isEmpty(),"each background cycle releases the document");
        check(!window.findChild<QTimer*>("libraryIndexRefreshTimer")->isActive(),"background index polling stops");
        suspendedMemory=privateMiB();window.showNormal();settle(65);
        check(!editor->document()->isEmpty(),"normal wake restores the selected note");
        lastMemory=privateMiB();if(cycle==3)warmMemory=lastMemory;
    }
    check(lastMemory<=warmMemory+16,"twenty wake cycles stay within the warm private-memory budget");
    window.showMinimized();settle(300);check(editor->document()->isEmpty(),"minimize releases the rich document");
    const auto args=qApp->arguments();const int soakAt=args.indexOf("--idle-soak-ms");
    const int soakMs=soakAt>=0?qBound(0,args.value(soakAt+1).toInt(),300000):0;
    const double idleMemory=privateMiB(),idleCpu=cpuSeconds();QElapsedTimer soak;soak.start();
    while(soak.elapsed()<soakMs){settle(qMin(10000,soakMs-int(soak.elapsed())));check(editor->document()->isEmpty(),"idle soak keeps the document unloaded");}
    check(privateMiB()<=idleMemory+16,"background soak stays within its private-memory budget");
    const double idleCpuUsed=cpuSeconds()-idleCpu;
    window.showNormal();window.close();settle(120);
    check(!window.isVisible() && editor->document()->isEmpty(),"a queued resume cannot reload a window that was immediately hidden");
    QJsonObject result{{"decodedWidth",decoded.width()},{"decodedHeight",decoded.height()},
        {"originalUnchanged",bytes()==original},{"wakeCycles",20},{"warmPrivateMiB",warmMemory},
        {"lastPrivateMiB",lastMemory},{"lastSuspendedMiB",suspendedMemory},
        {"idleSoakMs",soakMs},{"idleCpuSeconds",idleCpuUsed},{"idlePrivateMiBStart",idleMemory},
        {"idlePrivateMiBEnd",privateMiB()}};
    {
        // Render the whole article in reading order. Each local image has a
        // distinct URL; the editor must not pin every page until the next note.
        constexpr int pages = 18;
        const QColor originalColor("#236547");
        const auto path = [&](int i) { return fixtures.filePath(QStringLiteral("page-%1.png").arg(i)); };
        {
            QImage page(1400, 1000, QImage::Format_RGB32);
            page.fill(originalColor);
            check(page.save(path(0)), "article image fixture saves");
        }
        QString html;
        for (int i = 0; i < pages; ++i) {
            if (i) check(QFile::copy(path(0), path(i)), "article page prepared");
            html += QStringLiteral("<p><img src='%1'></p>").arg(QUrl::fromLocalFile(path(i)).toString());
        }
        NoteEditor album;
        album.resize(900, 700);
        const auto draw = [&](int i) {
            QTextImageFormat format;
            format.setName(QUrl::fromLocalFile(path(i)).toString());
            QImage surface(64, 48, QImage::Format_RGB32);
            surface.fill(Qt::white);
            QPainter painter(&surface);
            album.drawObject(&painter, surface.rect(), album.document(), 0, format);
            painter.end();
            return surface.pixelColor(32, 24);
        };
        const double start = privateMiB();
        album.setHtml(html);
        for (int i = 0; i < pages; ++i)
            check(draw(i) == originalColor, "article page is readable");
        const double growth = privateMiB() - start;
        std::cout << "ARTICLE pages=" << pages << " private_growth_mib=" << growth << '\n';
        result.insert("articlePages", pages);
        result.insert("articleGrowthMiB", growth);
        check(growth < 56, "inline image memory stays bounded across a long article");
        const auto recent = path(pages - 1);
        check(QFile::rename(recent, recent + ".paused") && draw(pages - 1) == originalColor,
              "repainting a recent page reuses its cached pixels");
        QImage replacement(64, 48, QImage::Format_RGB32);
        replacement.fill(Qt::cyan);
        check(replacement.save(path(0)) && draw(0) == QColor(Qt::cyan),
              "revisiting an evicted page reloads the existing file");
    }
    QFile evidence(output+"/runtime-performance.json");if(evidence.open(QIODevice::WriteOnly))evidence.write(QJsonDocument(result).toJson());
    std::cerr<<(ok?"PASS":"FAIL")<<": runtime performance\n";return ok;
}

bool runLightweightWorkflow(Database& database, const QString& output)
{
    bool ok = true;
    auto check = [&](bool valid, const char* message) {
        if (!valid) {
            ok = false;
            std::cerr << "FAIL LIGHTWEIGHT: " << message << '\n';
        }
    };
    QString error;
    const bool large = qApp->arguments().contains("--large-library");
    const int count = large ? 10000 : 1500;
    qint64 editableId = 0;
    for (int i = 0; i < count; ++i) {
        const QString title = QStringLiteral("航线 %1").arg(i);
        editableId = database.createNote(title, "<p>" + title + "</p>", title, &error);
        if (editableId <= 0)
            return false;
    }
    const auto id = database.saveStickyNote(0, "pinned", &error);
    if (id <= 0) return false;
    const auto prefix = QStringLiteral("stickyNotes/%1/").arg(id);
    QSettings().setValue(prefix + "open", true);
    QSettings().setValue(prefix + "pinned", true);
    qApp->setProperty("backgroundLaunch", true);
    QElapsedTimer timer;
    timer.start();
    MainWindow window(&database);
    window.setProperty("suppressTrayNotifications", true);
    window.showMinimized();
    QApplication::processEvents();
    const double launchMs = timer.nsecsElapsed() / 1e6;
    const double idle = privateMiB();
    auto isLight = [&] {
        return !window.findChild<NoteEditor*>() && !window.findChild<NotebookTree*>()
            && !window.findChild<QTimer*>("libraryIndexRefreshTimer");
    };
    check(isLight(), "background launch with pinned sticky does not build the workspace");
    StickyNoteWindow* sticky = nullptr;
    for (auto* widget : QApplication::topLevelWidgets())
        if (auto* candidate = qobject_cast<StickyNoteWindow*>(widget); candidate && candidate->noteId() == id)
            sticky = candidate;
    check(sticky && sticky->isVisible(), "pinned sticky is restored without the main editor");
    if (sticky) {
        sticky->findChild<QTextEdit*>()->setPlainText("edited while hidden");
        check(window.maintenanceRequest("save").value("ok").toBool()
            && database.note(id) && database.note(id)->plainText == "edited while hidden",
            "headless save flushes sticky edits");
        check(isLight(), "a sticky save never forces the full editor into memory");
    }
    timer.restart();
    window.showNormal();
    window.activateWindow();
    QApplication::processEvents();
    const double showMs = timer.nsecsElapsed() / 1e6;
    auto* tree = window.findChild<NotebookTree*>("noteList");
    auto* editor = window.findChild<NoteEditor*>("noteEditor");
    check(tree && tree->count() == count + 1 && editor, "first reveal loads all notes and sticky exactly once");
    if (!tree || !editor) return false;
    const double ready = privateMiB();
    window.resize(800, 680);
    QApplication::processEvents();
    auto* filter = window.findChild<QToolButton*>("catalogFilterToggle");
    auto* extra = window.findChild<QWidget*>("metadataFilterBar");
    auto* todos = window.findChild<QFrame*>("todoPane");
    check(filter && extra && extra->isHidden() && todos && todos->isHidden(),
          "opening a notebook without tasks prioritizes the note and the tree");
    if (filter && extra) {
        filter->click();
        QApplication::processEvents();
        check(filter->isVisible() && extra->isVisible(), "stage and purpose stay one click away");
        auto* tools = window.findChild<QFrame*>("formatBar");
        tree->setCurrentRow(tree->rowForNote(id));
        QApplication::processEvents();
        check(editor->isReadOnly() && tools && !tools->isVisible() && tree->height() >= 100,
            "the read-only sticky preview leaves room for the tree and filters");
        tree->setCurrentRow(tree->rowForNote(editableId));
        QApplication::processEvents();
        check(!editor->isReadOnly() && tools && tools->isVisible()
            && tools->childrenRect().right() < tools->width() && tree->height() >= 100,
            "the compact editor retains usable search, filters and tree");
        check(window.grab().save(output + "/narrow.png"), "narrow editor screenshot saves");
        window.findChild<QToolButton*>("stageCompleted")->click();
        filter->click();
        check(extra->isHidden() && tree->count() == 0 && filter->text().contains("1"),
              "hidden active filters remain identifiable");
        filter->click();
        window.findChild<QToolButton*>("stageAll")->click();
        filter->click();
        check(tree->count() == count + 1, "removing a filter restores every row");
    }
    window.resize(1280, 820);
    QApplication::processEvents();
    // A metadata-only update from another client must also reach cached notes.
    auto* title = window.findChild<QLineEdit*>("titleEdit");
    double switchMs = 0;
    if (large && tree->count() == count + 1) {
        QList<qint64> timings;
        for (int i = 1; i <= 40; ++i) {
            const int row = i * 227;
            timer.restart();
            tree->setCurrentRow(row);
            QApplication::processEvents();
            timings.append(timer.nsecsElapsed());
            check(title && title->text() == tree->item(row)->text(0),
                  "large-library selection opens the requested note");
        }
        std::sort(timings.begin(), timings.end());
        switchMs = timings.at(37) / 1e6;
    }
    if (tree->count() > 4 && title) {
        tree->setCurrentRow(3);
        const qint64 target = tree->item(3)->data(Qt::UserRole).toLongLong();
        const auto original = database.note(target);
        tree->setCurrentRow(4);
        Database peer;
        check(peer.open(&error) && peer.renameNote(target, "另一个窗口改过的标题", &error),
              "external rename succeeds");
        window.findChild<QToolButton*>("noteView_all")->click();
        tree->setCurrentRow(tree->rowForNote(target));
        check(original && title->text() == "另一个窗口改过的标题" && editor->toPlainText() == original->plainText,
              "cache reuses a matching body but displays the refreshed title");
        WorkspaceStore history(database);
        auto draft = history.snapshot(target, false, &error);
        if (draft) {
            draft->note.plainText = QStringLiteral("独立的恢复草稿");
            draft->note.html = QStringLiteral("<p>独立的恢复草稿</p>");
        }
        check(draft && history.saveDraft(target, *draft, &error), "recovery draft fixture saves");
        title->setText(QStringLiteral("仅改标题"));
        const bool renamed = window.maintenanceRequest("save").value("ok").toBool();
        const auto afterRename = database.note(target);
        check(renamed && original && afterRename && afterRename->title == "仅改标题"
                  && afterRename->html == original->html && afterRename->plainText == original->plainText
                  && afterRename->bodyRevision == original->bodyRevision
                  && afterRename->contentHash == original->contentHash,
              "a title edit never reserializes the body or advances its revision");
        const auto drafts = history.drafts(&error);
        check(drafts.size() == 1 && drafts.first().note.plainText == "独立的恢复草稿",
              "a title edit cannot discard an unrelated recovery draft");
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText(QStringLiteral("正文也有变化"));
        title->setText(QStringLiteral("正文标题一起保存"));
        const bool edited = window.maintenanceRequest("save").value("ok").toBool();
        const auto both = database.note(target);
        check(edited && original && both && both->title == "正文标题一起保存"
                  && both->bodyRevision == original->bodyRevision + 1
                  && both->plainText == original->plainText + QStringLiteral("正文也有变化"),
              "a later title edit cannot mask pending body edits");
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(2);
        editor->setTextCursor(cursor);
        window.showMinimized();
        settle(300);
        window.showNormal();
        settle(150);
        check(editor->textCursor().position() == 2, "resume preserves the reading position");
    }
    if (auto* action = window.findChild<QAction*>("storageSpaceAction")) {
        const auto directory = database.dataDirectory();
        check(QDir(directory).mkpath("attachments"), "create local attachment fixture");
        const auto legacyPath = QDir(directory).filePath("attachments/legacy.png");
        QImage oldCard(960, 720, QImage::Format_ARGB32);
        oldCard.fill(QColor(28, 44, 59, 191));
        {
            QImageWriter legacy(legacyPath, "PNG");
            legacy.setCompression(0);
            check(legacy.write(oldCard), "write a legacy uncompressed image");
        }
        const auto snapshot = BackupManager(directory).create(BackupKind::Manual);
        check(snapshot.created, "produce a real backup before inspecting space");
        const auto initial = StorageSpace::inspect(directory);
        const bool checkCompression = initial.canCompress && initial.attachments.eligible > 0;
        QTimer observer;
        QElapsedTimer watchdog;
        watchdog.start();
        bool captured = false;
        bool started = false;
        bool compressed = false;
        QObject::connect(&observer, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* compact = dialog->findChild<QPushButton*>("compactDatabase");
            if (compact && compact->isEnabled()) {
                if (!captured) {
                    // Do not publish a path containing a Windows account name.
                    dialog->findChild<QLabel*>("storageLocation")->setText(QStringLiteral("隔离测试资料 · 已隐藏本机路径"));
                    captured = dialog->grab().save(output + "/storage-space.png");
                }
                if (checkCompression && !compressed) {
                    auto* include = dialog->findChild<QCheckBox*>("includeNoteImages");
                    auto* compress = dialog->findChild<QPushButton*>("compressBackups");
                    check(include && include->isVisible() && !include->isChecked(),
                          "existing live images require explicit opt-in");
                    if (include) include->click();
                    check(compress && compress->isEnabled(), "compression is available after opt-in");
                    compressed = true;
                    if (compress) compress->click();
                    return;
                }
                if (!started) {
                    if (checkCompression) {
                        const auto after = StorageSpace::inspect(directory);
                        check(after.attachments.disk < initial.attachments.disk &&
                              QImage(legacyPath).convertToFormat(oldCard.format()) == oldCard,
                              "space recovered and actual image remains readable");
                    }
                    started = true;
                    compact->click();
                    check(!compact->isEnabled(), "storage operations cannot overlap");
                    return;
                }
                check(dialog->findChild<QLabel*>("storageOperationStatus")->text().contains("整理完成"),
                      "database compaction completes through the UI");
                dialog->accept();
            } else if (watchdog.elapsed() > 30000) {
                dialog->reject();
            }
        });
        observer.start(30);
        action->trigger();
        observer.stop();
        check(captured && started, "storage panel loads asynchronously and can close");
    } else check(false, "storage panel has a menu entry");
    auto* search = window.findChild<QLineEdit*>("searchEdit");
    auto press = [](QWidget* widget, Qt::Key key) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
    };
    window.activateWindow();
    QApplication::processEvents();
    search->setFocus();
    check(search->hasFocus(), "search has keyboard focus before accepting a result");
    timer.restart();
    search->setText("航线 148");
    press(search, Qt::Key_Return);
    QApplication::processEvents();
    const double findMs = timer.nsecsElapsed() / 1e6;
    check(tree->count() == 11 && editor->hasFocus() && editor->toPlainText().startsWith("航线 148"),
          "Enter accepts search immediately without waiting for the debounce timer");
    window.findChild<QPushButton*>("primaryButton")->click();
    check(title && search->text().isEmpty() && tree->count() == count + 2,
          "new note clears search immediately");
    if (title) {
        check(title->hasFocus(), "new note starts in its title");
        title->setText("一页新笔记");
        press(title, Qt::Key_Return);
        check(editor->hasFocus(), "Enter moves from the title to the writing surface");
    }
    QImage card(1280, 720, QImage::Format_ARGB32);
    card.fill(QColor(21, 63, 83, 127));
    for (int line = 10; line < card.height(); line += 24)
        for (int x = 80; x < 870; ++x) card.setPixelColor(x, line, Qt::white);
    editor->imagePasted(card);
    editor->imagePasted(card);
    auto files = QDir(database.dataDirectory() + "/attachments").entryInfoList({"*.png"}, QDir::Files);
    files.removeIf([](const QFileInfo& f){ return f.fileName() == "legacy.png"; });
    check(files.size() == 1, "two identical pastes share a lossless file");
    if (files.isEmpty()) return false;
    const auto bytes = files.first().size();
    check(bytes < card.sizeInBytes() / 10, "screenshot PNG size is much smaller than raw pixels");
    check(QImage(files.first().absoluteFilePath()).convertToFormat(card.format()) == card,
          "stored image keeps pixel colors and alpha");
    check(window.maintenanceRequest("save").value("ok").toBool()
          && editor->toHtml().count("<img") == 2, "both image insertions persist");
    window.showMinimized();
    settle(300);
    if (sticky) {
        sticky->findChild<QTextEdit*>()->setPlainText("edited after suspension");
        check(sticky->flushSave() && editor->document()->isEmpty(),
              "hidden sticky saves leave the suspended editor empty");
    }
    window.showNormal();
    settle(120);
    check(editor->toHtml().count("<img") == 2, "both images survive suspension and reload");
    if (sticky) sticky->close();
    QJsonObject stats{{"notes", count}, {"launchMs", launchMs}, {"backgroundMiB", idle}, {"searchMs", findMs},
        {"showMs", showMs}, {"visibleMiB", ready}, {"pngBytes", bytes}, {"pngFiles", files.size()}};
    if (large) stats.insert("switchP95Ms", switchMs);
    QFile evidence(output + "/lightweight.json");
    check(evidence.open(QIODevice::WriteOnly) && evidence.write(QJsonDocument(stats).toJson()) > 0,
        "lightweight measurements written");
    std::cerr << QJsonDocument(stats).toJson(QJsonDocument::Compact).constData() << '\n';
    return ok;
}

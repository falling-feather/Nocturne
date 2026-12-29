#include "Database.h"
#include "MainWindow.h"
#include "NoteEditor.h"
#include "StyleLibrary.h"
#include "StyleLibraryView.h"
#include "StylePreview.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDialog>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonObject>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <functional>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
class HiddenDialogs final : public QObject {
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Polish)
            if (auto* dialog = qobject_cast<QDialog*>(watched)) dialog->setAttribute(Qt::WA_DontShowOnScreen);
        return false;
    }
};
bool waitFor(const std::function<bool()>& predicate, int milliseconds = 10000)
{
    if (predicate()) return true;
    QEventLoop loop;
    QTimer poll, timeout;
    timeout.setSingleShot(true);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (predicate()) loop.quit(); });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start(25);
    timeout.start(milliseconds);
    loop.exec();
    return predicate();
}
}

bool runStyleWorkspaceNativeTests(Database& database, const QString& outputDirectory)
{
    HiddenDialogs hiddenDialogs;
    qApp->installEventFilter(&hiddenDialogs);
    bool ok = true;
    auto check = [&](bool result, const char* label) {
        if (!result) { ok = false; std::cerr << "FAIL STYLE WORKSPACE: " << label << '\n'; }
        return result;
    };
    QSettings().setValue("appearance/theme", "starsea");
    MainWindow window(&database);
    // Exercise native child HWNDs while keeping every test window off the user's screen.
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440, 900);
    window.show();
    auto* editor = window.findChild<NoteEditor*>("noteEditor");
    const auto noteHtml = editor->toHtml();
    const auto position = editor->textCursor().position();
    window.findChild<QAction*>("styleLibraryAction")->trigger();
    window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-empty.png"));
    auto* view = window.findChild<StyleLibraryView*>("styleLibraryWorkspace");
    if (!check(view && view->isVisible() && !view->isWindow() && !QApplication::activeModalWidget(), "inline empty library")) return false;
    auto* preview = view->findChild<StylePreview*>();
    auto* projects = view->findChild<QListWidget*>("styleProjects");
    auto* tabs = view->findChild<QTabWidget*>("styleTabs");
    check(projects->count() == 0 && !preview->running() && view->findChild<QLabel*>("styleLibraryEmpty")->isVisible(), "empty library does not launch a browser");
    check(!window.findChild<QAction*>("deleteNoteAction")->isEnabled()
        && !window.findChild<QAction*>("headingLevel1")->isEnabled(), "note editing shortcuts stay inactive while browsing projects");

    StyleLibraryStore store(database);
    QString error;
    const auto library = store.ensureLibrary(&error);
    const auto sampleRoot = QCoreApplication::applicationDirPath() + "/style-examples/moonbay";
    const auto first = store.ensureExample(library, sampleRoot, &error);
    QTemporaryDir other(QDir::tempPath() + "/NocturneStyleWorkspace-XXXXXX");
    QFile source(other.filePath("index.html"));
    check(source.open(QIODevice::WriteOnly), "second project fixture opens");
    source.write("<!doctype html><html><head><title>Second project</title></head><body><main class='destinations' style='display:grid'>Second project</main></body></html>");
    source.close();
    const auto second = store.addProject(library, {QStringLiteral("制作中的页面"), other.path(), "index.html"}, &error);
    const auto materials = store.addProject(library, {QStringLiteral("参考素材"), other.path()}, &error);
    const auto missingPath = other.filePath("missing.html");
    QFile missing(missingPath);
    check(missing.open(QIODevice::WriteOnly), "missing entry fixture opens");
    missing.write("<html>temporary</html>"); missing.close();
    const auto absent = store.addProject(library, {QStringLiteral("入口已移走"), other.path(), "missing.html"}, &error);
    check(QFile::remove(missingPath), "missing entry fixture removed from its isolated directory");
    if (!check(!first.isEmpty() && !second.isEmpty() && !materials.isEmpty() && !absent.isEmpty(), "projects register in isolated library")) return false;
    view->findChild<QToolButton*>("refreshStyleProjects")->click();
    auto select = [&](const QString& id) {
        for (int row = 0; row < projects->count(); ++row)
            if (projects->item(row)->data(Qt::UserRole).toString() == id) {
                projects->setCurrentRow(row);
                return true;
            }
        return false;
    };
    check(projects->count() == 4, "left sidebar lists all projects");
    int loads = 0;
    int snapshots = 0;
    QJsonObject probe;
    QObject::connect(preview, &StylePreview::loaded, &window, [&] { ++loads; });
    QObject::connect(preview, &StylePreview::snapshotSaved, &window, [&](const QString&) { ++snapshots; });
    QObject::connect(preview, &StylePreview::probeResult, &window, [&](const QJsonObject& result) { probe = result; });
    check(select(first), "select example project");
    if (!check(waitFor([&] { return loads > 0; }), "project click automatically loads its real webpage")) return false;
    const auto snapshot = store.previewPath(library, first);
    const auto previousSnapshot = snapshots;
    preview->capture();
    check(waitFor([&] { return snapshots > previousSnapshot && QFileInfo(snapshot).size() > 1000; }), "real webpage snapshot");
    const QImage pageImage(snapshot);
    pageImage.save(QDir(outputDirectory).filePath("Nocturne-style-webpage.png"));
    // QWidget::grab excludes WebView2's native child surface. Fill only that
    // exact rectangle with its real CapturePreview output for documentation.
    auto* location = view->findChild<QLabel*>("styleProjectLocation");
    const auto realLocation = location->text();
    location->setText(QStringLiteral("示例项目，本机路径已隐藏"));
    auto workspaceImage = window.grab();
    location->setText(realLocation);
    {
        QPainter painter(&workspaceImage);
        painter.drawImage(QRect(preview->mapTo(&window, QPoint()), preview->size()), pageImage);
    }
    workspaceImage.save(QDir(outputDirectory).filePath("Nocturne-style-library.png"));
    preview->probe();
    check(waitFor([&] { return !probe.isEmpty(); }), "real DOM returns");
    check(probe.value("images").toBool() && probe.value("grid").toBool()
        && probe.value("saved").toBool() && probe.value("filtered").toBool() && probe.value("detail").toBool(), "images, CSS and webpage interactions");
    check(!QApplication::activeModalWidget(), "webpage opens without application dialog");
#ifdef Q_OS_WIN
    check(IsChild(reinterpret_cast<HWND>(window.winId()), reinterpret_cast<HWND>(preview->winId())), "web preview belongs to the main window");
    check(!IsWindowVisible(reinterpret_cast<HWND>(window.winId())), "native test never displays a desktop window");
#endif

    // Narrow widths re-lay the live page, not a picture of it.
    view->findChild<QToolButton*>("previewWidth_390")->click();
    check(waitFor([&] { return preview->width() == 390; }, 1000), "phone width narrows the live page");
    view->findChild<QToolButton*>("previewWidth_0")->click();
    check(waitFor([&] { return preview->width() > 800; }, 1000), "full width returns");
    auto* gallery = view->findChild<QListWidget*>("styleGallery");
    auto* galleryButton = view->findChild<QToolButton*>("styleGalleryButton");
    galleryButton->click();
    check(waitFor([&] { return !preview->running(); }, 4500) && gallery->isVisible() && gallery->count() == 4,
        "the gallery lays out every project and releases the browser");
    window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-gallery.png"));
    loads = 0;
    gallery->itemClicked(gallery->item([&] {
        for (int row = 0; row < gallery->count(); ++row)
            if (gallery->item(row)->data(Qt::UserRole).toString() == first) return row;
        return 0;
    }()));
    check(!gallery->isVisible() && waitFor([&] { return loads > 0; }), "choosing a picture opens its page");

    tabs->setCurrentIndex(1);
    check(waitFor([&] { return !preview->running(); }, 4500), "assets tab releases the browser");
    auto* assets = view->findChild<QListWidget*>("styleAssets");
    check(assets->count() == 2, "original image assets retained");
    assets->setCurrentRow(1);
    check(!view->findChild<QLabel*>("styleAssetImage")->pixmap().isNull()
        && view->findChild<QLabel*>("styleAssetDetails")->text().contains("moonbay.png"), "asset click shows a fitted image and details inline");
    window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-assets.png"));
    tabs->setCurrentIndex(2);
    window.resize(980, 700);
    check(view->width() <= window.width() && view->findChild<QWidget*>("styleNavigation")->width() == 242, "compact main window keeps project navigation within bounds");
    window.resize(1440, 900);

    int previous = loads;
    select(second);
    check(waitFor([&] { return loads > previous; }), "switch project loads a new webpage");
    probe = {};
    preview->probe();
    check(waitFor([&] { return probe.value("title").toString() == "Second project"; }), "preview switches to the selected source directory");
    select(first); select(second); select(materials);
    check(waitFor([&] { return !preview->running(); }, 4500), "rapid switching to a material project cancels pending browser restarts");
    check(tabs->currentIndex() == 1 && view->findChild<QLabel*>("styleAssetImage")->pixmap().isNull(), "material-only project opens inline empty assets");
    select(absent);
    check(!preview->running() && view->findChild<QLabel*>("stylePreviewStatus")->text().contains(QStringLiteral("不可用")), "missing webpage entry reports inline without launching a browser");
    view->findChild<QLineEdit*>("styleProjectSearch")->setText("no matching project");
    check(projects->count() == 0, "project search is scoped to the sidebar");
    view->findChild<QLineEdit*>("styleProjectSearch")->clear();

    previous = loads;
    select(second);
    check(waitFor([&] { return loads > previous; }), "project reopens after rapid switch");
    view->findChild<QPushButton*>("stopStylePreview")->click();
    check(waitFor([&] { return !preview->running(); }, 4500), "explicit stop releases browser");
    view->findChild<QPushButton*>("startStylePreview")->click();
    view->findChild<QPushButton*>("startStylePreview")->click();
    view->findChild<QPushButton*>("stopStylePreview")->click();
    check(waitFor([&] { return !preview->running(); }, 4500), "stop cancels consecutive reloads");
    previous = loads;
    view->findChild<QPushButton*>("startStylePreview")->click();
    check(waitFor([&] { return loads > previous; }), "reload resumes webpage");
    window.hide();
    check(waitFor([&] { return !preview->running(); }, 4500), "hiding main window releases browser");
    previous = loads;
    window.show();
    check(waitFor([&] { return loads > previous; }), "restoring main window resumes selected webpage");
    view->findChild<QPushButton*>("returnToNotesButton")->click();
    check(waitFor([&] { return !preview->running(); }, 4500), "return to notes releases browser");
    check(editor->isVisible() && editor->toHtml() == noteHtml && editor->textCursor().position() == position, "note contents and cursor preserved across web browsing");
    check(window.findChild<QAction*>("deleteNoteAction")->isEnabled(), "note actions restore on return");
    window.findChild<QToolButton*>("styleLibraryButton")->click();
    check(window.findChildren<StyleLibraryView*>().size() == 1, "rail reuses the same inline workspace");
    window.findChild<QToolButton*>("libraryButton")->click();
    waitFor([&] { return !preview->running(); }, 4500);
    check(!view->isVisible() && !QApplication::activeModalWidget(), "library rail returns to notes");
    {
        window.findChild<QToolButton*>("styleLibraryButton")->click();
        tabs->setCurrentIndex(2);
        auto* description = view->findChild<QPlainTextEdit*>("styleProjectDescription");
        description->setPlainText(QStringLiteral("本地未保存的说明"));
        QTemporaryDir incoming(QDir::tempPath() + "/NocturneRegistration-XXXXXX");
        QFile html(incoming.filePath("index.html"));
        check(html.open(QIODevice::WriteOnly), "registration HTML fixture opens");
        const QByteArray htmlBytes("<!doctype html><title>Registered</title><main class='destinations' style='display:grid'><p>Original source</p><img src='cover.png'></main>");
        html.write(htmlBytes); html.close();
        QFile css(incoming.filePath("style.css"));
        check(css.open(QIODevice::WriteOnly), "registration source fixture opens");
        css.write("body { color: cyan; }"); css.close();
        QImage image(4, 4, QImage::Format_ARGB32);
        image.fill(Qt::cyan);
        check(image.save(incoming.filePath("cover.png")), "registration image fixture saves");
        check(store.setEnabled(library, true, &error), "share only the isolated registration library");
        QProcess mcp;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("NOCTURNE_ALLOW_TEST_PROFILE", "1");
        mcp.setProcessEnvironment(env);
        mcp.start(QCoreApplication::applicationDirPath() + "/Nocturne.exe",
            {"--mcp", "--style-library", library, "--data-directory", database.dataDirectory()});
        check(mcp.waitForStarted(2000), "real registration MCP starts in isolated profile");
        int requestId = 0;
        QByteArray pending;
        auto request = [&](const QString& method, const QJsonObject& args) {
            const int id = ++requestId;
            mcp.write(QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id},
                {"method", method}, {"params", args}}).toJson(QJsonDocument::Compact) + '\n');
            if (!check(waitFor([&] {
                pending += mcp.readAllStandardOutput();
                return pending.contains('\n') || mcp.state() == QProcess::NotRunning;
            }), "real registration MCP responds")) return QJsonObject();
            if (!pending.contains('\n')) {
                check(false, "registration MCP exited before responding");
                std::cerr << mcp.readAllStandardError().toStdString() << '\n';
                return QJsonObject();
            }
            const auto end = pending.indexOf('\n');
            const auto reply = QJsonDocument::fromJson(pending.left(end)).object();
            pending.remove(0, end + 1);
            check(reply.value("id").toInt() == id && !reply.contains("error"), "registration protocol reply");
            return reply.value("result").toObject();
        };
        auto call = [&](const QString& tool, const QJsonObject& args) {
            const auto reply = request("tools/call", {{"name", tool}, {"arguments", args}});
            check(!reply.value("isError").toBool(), "registration tool succeeds");
            return QJsonDocument::fromJson(reply.value("content").toArray().first().toObject()
                .value("text").toString().toUtf8()).object();
        };
        request("initialize", {{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
            {"clientInfo", QJsonObject{{"name", "StyleRegistrationTest"}, {"version", "1"}}}});
        const auto tools = request("tools/list", {}).value("tools").toArray();
        int writers = 0;
        for (const auto& tool : tools)
            if (!tool.toObject().value("annotations").toObject().value("readOnlyHint").toBool()) ++writers;
        check(tools.size() == 9 && writers == 2, "only project and asset registration tools can write");
        const QJsonObject input{{"name", "MCP Incoming"}, {"root", incoming.path()}, {"stage", "ready"},
            {"description", "Imported through the real stdio protocol"}};
        const auto registration = call("register_project", input);
        const auto id = registration.value("project").toObject().value("id").toString();
        check(registration.value("created").toBool() && !id.isEmpty(), "real stdio project registration");
        const auto retry = call("register_project", input);
        check(!retry.value("created").toBool() && retry.value("project").toObject().value("id").toString() == id,
            "real stdio retry reuses project");
        const auto registeredAsset = call("register_asset", {{"project_id", id}, {"path", "cover.png"}});
        check(registeredAsset.value("created").toBool(), "real stdio asset registration");
        check(waitFor([&] {
            for (int row = 0; row < projects->count(); ++row)
                if (projects->item(row)->data(Qt::UserRole).toString() == id) return true;
            return false;
        }, 3500), "open sidebar automatically picks up MCP registration");
        check(description->toPlainText() == QStringLiteral("本地未保存的说明"), "external registration preserves local draft");
        view->findChild<QPushButton*>("discardStyleProject")->click();
        check(select(id), "registered project is selectable without reopening library");
        tabs->setCurrentIndex(1);
        check(assets->count() == 1 && view->findChild<QLabel*>("styleAssetDetails")->text().contains("cover.png"),
            "newly registered asset appears in main-window material view");
        check(call("read_project", {{"project_id", id}}).value("stage").toString() == "ready"
            && call("list_assets", {{"project_id", id}}).value("assets").toArray().size() == 1,
            "registered metadata is readable through MCP");
        call("register_asset", {{"project_id", id}, {"path", "style.css"}, {"kind", "source"}});
        check(waitFor([&] { return assets->count() == 2; }, 3500), "registered source material appears automatically");
        assets->setCurrentRow(1);
        check(view->findChild<QLabel*>("styleAssetImage")->text().contains(QStringLiteral("源码素材")),
            "source material is not mistaken for an unavailable image");
        assets->itemDoubleClicked(assets->currentItem());
        check(tabs->currentIndex() == 3
            && view->findChild<QPlainTextEdit*>("styleSourceCode")->toPlainText().contains("color: cyan"),
            "double clicking source material opens the existing inline source viewer");
        check(html.open(QIODevice::ReadOnly) && html.readAll() == htmlBytes, "MCP preserves original HTML bytes");
        html.close();
        tabs->setCurrentIndex(2);
        QTimer acceptCopy;
        QObject::connect(&acceptCopy, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog && dialog->objectName() == "nocturneMessageDialog") {
#ifdef Q_OS_WIN
                check(!IsWindowVisible(reinterpret_cast<HWND>(dialog->winId())), "native confirmation stays off screen");
#endif
                auto* yes = dialog->findChild<QPushButton*>("messageButton_16384");
                if (yes) yes->click();
            }
        });
        acceptCopy.start(30);
        view->findChild<QPushButton*>("preserveStyleProject")->click();
        acceptCopy.stop();
        check(store.project(library, id)->storage == StorageMode::Managed
            && !view->findChild<QPushButton*>("preserveStyleProject")->isEnabled(),
            "project overview converts the existing project to a saved copy");
        check(incoming.remove(), "remove isolated original webpage directory");
        const auto repeatSaved = call("register_project", {{"name", "retry"}, {"root", incoming.path()},
            {"storage", "managed"}});
        check(repeatSaved.value("project").toObject().value("id").toString() == id
            && repeatSaved.value("project").toObject().value("storage").toString() == "managed",
            "MCP managed retry reuses saved copy after original removal");
        previous = loads;
        tabs->setCurrentIndex(0);
        check(waitFor([&] { return loads > previous; }), "saved webpage previews after original removal");
        probe = {};
        preview->probe();
        check(waitFor([&] { return probe.value("title").toString() == "Registered"; }),
            "native preview renders the saved webpage");
        mcp.closeWriteChannel();
        check(waitFor([&] { return mcp.state() == QProcess::NotRunning; }, 3000), "registration MCP exits normally");
        window.findChild<QToolButton*>("libraryButton")->click();
        check(waitFor([&] { return !preview->running(); }, 4500), "registration workflow releases preview");
    }
#ifdef Q_OS_WIN
    check(!IsWindowVisible(reinterpret_cast<HWND>(window.winId())), "all native verification stayed hidden");
#endif
    std::cout << (ok ? "PASS" : "FAIL") << ": main-window projects, embedded webpages, inline assets and lifecycle\n";
    return ok;
}

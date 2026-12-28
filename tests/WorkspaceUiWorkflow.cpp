#include "Database.h"
#include "WorkspaceStore.h"
#include "BackupManager.h"
#include "SourceFile.h"
#include "DocumentImporter.h"
#include "MainWindow.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "StickyNoteWindow.h"
#include "AiExchange.h"
#include "MemoryLibrary.h"
#include "MetadataStore.h"
#include "StyleLibrary.h"
#include "PdfDocument.h"
#include <QTabWidget>
#include "VoiceAudio.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QImage>
#include <QPdfWriter>
#include <QPainter>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrl>
#include <QTimer>
#include <QToolButton>
#include <functional>
#include <iostream>

namespace
{
void settle(int ms = 260)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}
}
bool runWorkspaceUiTests(Database& database, MainWindow& window, const QString& outputDirectory)
{
    bool ok = true;
    QString error;
    WorkspaceStore store(database);
    auto check = [&](bool condition, const char* message)
    {
        if (!condition)
        {
            ok = false;
            std::cerr << "FAIL WORKSPACE UI: " << message << '\n';
        }
    };
    auto* search = window.findChild<QLineEdit*>("searchEdit");
    auto* filter = window.findChild<QComboBox*>("folderFilter");
    auto* editor = window.findChild<NoteEditor*>("noteEditor");
    auto* source = window.findChild<QPlainTextEdit*>("sourceEditor");
    auto* body = window.findChild<QStackedWidget*>("bodyStack");
    auto open = [&](const QString& title)
    {
        filter->setCurrentIndex(0);
        search->setText(title);
        settle(400);
    };
    std::cerr << "WORKSPACE UI stage: whole-note math conversion\n";
    const auto mathId = database.createNote(QStringLiteral("全文公式转换回归"),
        QStringLiteral("<h2>几何关系</h2><p>角度 \\theta_i 与测量方向。</p><p>\\varphi_i=\\frac{\\pi\\theta_i}{180}</p><p>代码与原文可以保留。</p>"),
        QStringLiteral("几何关系\n角度 \\theta_i 与测量方向。\n\\varphi_i=\\frac{\\pi\\theta_i}{180}\n代码与原文可以保留。"), &error);
    open(QStringLiteral("全文公式转换回归"));
    auto* convertMath = window.findChild<QAction*>("convertAllMathAction");
    auto* convertButton = window.findChild<QToolButton*>("convertAllMathButton");
    check(convertMath && convertButton && convertButton->isEnabled(), "whole-note math has an enabled header entry");
    if (convertMath) {
        const auto otherBefore = database.listNoteSummaries().size();
        convertMath->trigger();
        check(database.note(mathId)->html.count("nocturne-math:") == 2 && database.listNoteSummaries().size() == otherBefore,
            "header conversion saves only current note formulas");
        bool checkpoint = false;
        for (const auto& version : store.versions(mathId))
            if (version.reason == QStringLiteral("全文公式转换前")) checkpoint = !store.version(version.id)->note.html.contains("nocturne-math:");
        check(checkpoint, "whole-note conversion preserves the original in history");
        check(window.grab().save(QDir(outputDirectory).filePath("Nocturne-math-bulk.png")), "bulk formula screenshot saves");
        editor->undo(); settle(1000);
        check(!database.note(mathId)->html.contains("nocturne-math:"), "whole-note undo persists the original formulas");
        editor->redo(); settle(1000);
        check(database.note(mathId)->html.count("nocturne-math:") == 2, "whole-note redo persists the converted formulas");
    }
    {
        QTemporaryDir mathFiles;
        const QString sourcePath = mathFiles.filePath("formula.md");
        const QByteArray originalMath = QByteArray::fromHex("efbbbf") + "---\r\nlabel: \\theta\r\n---\r\n\r\n\\frac{1}{2}\r\n\r\n![image](img/a.png)\r\n";
        QFile mathFile(sourcePath); check(mathFile.open(QIODevice::WriteOnly), "math source fixture opens");
        mathFile.write(originalMath); mathFile.close();
        QString html, plain; QByteArray raw;
        check(DocumentImporter::readDocument(sourcePath, &html, &plain, &raw, &error), "math source renders");
        const auto baseline = SourceFile::read(sourcePath);
        bool skipped = false;
        const auto sourceId = database.linkNote(baseline->path, baseline->hash, "md", QStringLiteral("外部公式转换回归"), html, plain, 0, &skipped, &error, &raw);
        open(QStringLiteral("外部公式转换回归"));
        check(convertButton && convertButton->isEnabled(), "source notes retain the header conversion entry");
        if (convertMath) {
            convertMath->trigger();
            const auto saved = SourceFile::read(sourcePath);
            QByteArray expected = originalMath;
            expected.replace("\\frac{1}{2}", "$$\r\n\\frac{1}{2}\r\n$$");
            check(saved && saved->bytes == expected && body->currentIndex() == 0 && editor->toHtml().contains("nocturne-math:"),
                "source conversion preserves BOM, CRLF, metadata and images, then displays preview");
            window.findChild<QToolButton*>("sourceToggle")->click(); source->undo(); settle(1000);
            check(SourceFile::read(sourcePath)->bytes == originalMath && database.linkedSource(sourceId).has_value(),
                "source conversion undo uses safe writeback and preserves the linked path");
        }
        const QString htmlPath = mathFiles.filePath("formula.htm");
        const QByteArray htmlSource = "<!DOCTYPE html><p>\\gamma_i</p><pre>\\theta_i</pre>";
        QFile htmlFile(htmlPath); check(htmlFile.open(QIODevice::WriteOnly), "HTML math fixture opens");
        htmlFile.write(htmlSource); htmlFile.close();
        check(DocumentImporter::readDocument(htmlPath, &html, &plain, &raw, &error), "HTML math source renders");
        const auto htmlBaseline = SourceFile::read(htmlPath);
        database.linkNote(htmlBaseline->path, htmlBaseline->hash, "htm", QStringLiteral("HTML公式预览回归"), html, plain, 0, &skipped, &error, &raw);
        open(QStringLiteral("HTML公式预览回归"));
        if (convertMath) {
            convertMath->trigger();
            check(SourceFile::read(htmlPath)->bytes == htmlSource && body->currentIndex() == 0
                    && editor->toHtml().count("nocturne-math:") == 1,
                "HTML conversion changes preview only and excludes HTML code blocks");
        }
    }
    auto modal = [&](const QString& name, const std::function<void()>& launch,
                     const std::function<void(QDialog*)>& inspect)
    {
        bool seen = false;
        QTimer driver, timeout;
        timeout.setSingleShot(true);
        QObject::connect(&driver, &QTimer::timeout, &window,
            [&]
            {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (dialog && dialog->objectName() == name && !seen)
                {
                    seen = true;
                    inspect(dialog);
                }
            });
        QObject::connect(&timeout, &QTimer::timeout, &window,
            [&]
            {
                check(false, "modal workflow timeout");
                std::cerr << "MODAL expected=" << name.toStdString() << " seen=" << seen
                    << " active=" << (QApplication::activeModalWidget() ? QApplication::activeModalWidget()->objectName().toStdString() : "none") << '\n';
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                    dialog->reject();
            });
        driver.start(30);
        timeout.start(6000);
        launch();
        driver.stop();
        timeout.stop();
        check(seen, "expected original dialog opens");
    };
    std::cerr << "WORKSPACE UI stage: refresh changes\n";
    {
        QTemporaryDir refreshFiles;
        const auto write = [&](const QString& name, const QByteArray& text) {
            QFile file(refreshFiles.filePath(name));
            return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(text) == text.size();
        };
        check(write("existing.md", "OLD_REFRESH_TEXT") && write("missing.txt", "KEEP_MISSING"), "refresh fixtures save");
        DocumentImporter initial({refreshFiles.path()}, 0, nullptr, true, QStringLiteral("刷新明细回归"));
        initial.runNow();
        const auto rootId = database.ensureLinkedFolder(QFileInfo(refreshFiles.path()).canonicalFilePath(), QStringLiteral("刷新明细回归"), 0, &error);
        qint64 missingId = 0;
        for (const auto& note : database.listNoteSummaries()) if (note.title == "missing") missingId = note.id;
        open("existing");
        search->clear(); settle(400);
        auto* tree = window.findChild<NotebookTree*>();
        const auto selectRoot = [&] {
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                auto* item = tree->topLevelItem(i);
                if (item->data(0, Qt::UserRole).toLongLong() == rootId) { tree->setCurrentItem(item); item->setExpanded(true); return true; }
            }
            return false;
        };
        check(initial.errors.isEmpty() && selectRoot(), "refresh selects only its registered fixture root");
        check(write("existing.md", "NEW_REFRESH_TEXT") && write("new.md", "ADDED_REFRESH_TEXT")
                && QFile::remove(refreshFiles.filePath("missing.txt")), "refresh changes include update, addition and missing source");
        auto* refresh = window.findChild<QAction*>("refreshSourcesAction");
        auto* refreshButton = window.findChild<QToolButton*>("refreshLinkedFoldersButton");
        const auto waitForRefresh = [&] {
            QEventLoop loop;
            QTimer poll;
            QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (refreshButton->isEnabled()) loop.quit(); });
            QTimer::singleShot(7000, &loop, &QEventLoop::quit);
            poll.start(30); loop.exec();
            check(refreshButton->isEnabled(), "background refresh completes");
        };
        modal("refreshChangesDialog", [&] { refresh->trigger(); waitForRefresh(); }, [&](QDialog* dialog) {
            auto* list = dialog->findChild<QListWidget*>("refreshChangesList");
            auto* details = dialog->findChild<QPlainTextEdit*>("refreshChangeDetails");
            bool updated = false, added = false, missing = false;
            for (int i = 0; i < list->count(); ++i) {
                list->setCurrentRow(i);
                const auto text = list->item(i)->text();
                if (text.contains("existing.md")) updated = text.contains(QStringLiteral("更新"))
                    && details->toPlainText().contains("-OLD_REFRESH_TEXT") && details->toPlainText().contains("+NEW_REFRESH_TEXT");
                if (text.contains("new.md")) added = details->toPlainText().contains("ADDED_REFRESH_TEXT");
                if (text.contains("missing.txt")) missing = details->toPlainText().contains(QStringLiteral("没有自动删除"));
            }
            check(updated && added && missing, "refresh dialog gives real diff, addition and missing-source details");
            bool collapsed = true;
            for (int i = 0; i < tree->topLevelItemCount(); ++i) collapsed &= !tree->topLevelItem(i)->isExpanded();
            check(collapsed, "manual refresh leaves the visible tree collapsed");
            check(database.note(missingId).has_value(), "manual refresh retains missing-source notes");
            check(store.cachedSource(missingId) == "KEEP_MISSING", "manual refresh retains missing-source cached bytes");
            list->setCurrentRow(0);
            check(dialog->grab().save(QDir(outputDirectory).filePath("Nocturne-refresh-changes.png")), "refresh detail screenshot saves");
            dialog->findChild<QPushButton*>("closeRefreshChangesButton")->click();
        });
        check(database.softDeleteNote(missingId, &error) && selectRoot(), "deleted source is excluded from further reports");
        bool unexpectedDialog = false;
        QTimer guard;
        QObject::connect(&guard, &QTimer::timeout, &window, [&] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) { unexpectedDialog = true; dialog->reject(); }
        });
        guard.start(30); refresh->trigger(); waitForRefresh(); guard.stop();
        check(!unexpectedDialog && !window.findChild<QAction*>("refreshChangesAction")->isEnabled(),
            "unchanged refresh does not open a dialog or revive a deleted source");
    }
    std::cerr << "WORKSPACE UI stage: source safety\n";
    {
        QTemporaryDir pdfFiles;
        const auto path=pdfFiles.filePath(QStringLiteral("PDF阅读回归.pdf"));
        {QPdfWriter writer(path);QPainter painter(&writer);painter.drawText(120,180,"PDF read only fixture");}
        const auto original=PdfDocument::inspect(path,&error);
        DocumentImporter importer({pdfFiles.path()},0,nullptr,true);importer.runNow();
        const auto id=importer.lastNoteId;
        check(original&&id>0&&importer.errors.isEmpty()&&database.linkedSource(id)->sourceKind=="pdf"
                &&store.cachedSource(id).isEmpty(),"PDF imports as a reference without binary SQLite cache");
        open(QStringLiteral("PDF阅读回归"));
        check(body->currentWidget()->objectName()=="pdfReader"&&editor->isReadOnly()
                &&!window.findChild<QAction*>("convertAllMathAction")->isEnabled(),"PDF opens in the reader and disables text conversion");
        check(!SourceFile::read(path,&error),"PDF cannot enter the text editing path");
        window.findChild<QLineEdit*>("titleEdit")->setText(QStringLiteral("PDF资料改名"));
        check(window.maintenanceRequest("save").value("ok").toBool()
                &&database.note(id)->title==QStringLiteral("PDF资料改名")&&PdfDocument::inspect(path)->hash==original->hash,
            "background save renames PDF metadata and preserves all PDF bytes");
        modal("nocturneMessageDialog",[&]{window.findChild<QToolButton*>("preserveSourceButton")->click();},
            [&](QDialog* dialog){dialog->findChild<QPushButton*>("messageButton_16384")->click();});
        const auto stored=database.linkedSource(id);
        check(stored&&stored->sourcePath!=path&&ManagedStorage(database).containing(stored->sourcePath)
                &&PdfDocument::inspect(stored->sourcePath)->hash==original->hash&&PdfDocument::inspect(path)->hash==original->hash,
            "preserving a PDF keeps its note ID, full bytes and original file");
        const auto beforeCount=database.listNoteSummaries().size();
        DocumentImporter refresh({pdfFiles.path()},0,nullptr,true);refresh.setRefreshMode();refresh.runNow();
        check(refresh.imported==0&&database.listNoteSummaries().size()==beforeCount,"refresh does not reimport the original after preserving a PDF copy");
        check(window.maintenanceRequest("save").value("ok").toBool(),"background save accepts a read-only PDF without rewriting it");
    }
    {
        QTemporaryDir occupied;
        QFile keep(occupied.filePath("保留.txt"));
        check(keep.open(QIODevice::WriteOnly) && keep.write("keep") == 4, "occupied migration target fixture"); keep.close();
        const auto sourceBefore = database.dataDirectory();
        modal("storageSettingsDialog", [&] { window.findChild<QAction*>("storageSettingsAction")->trigger(); },
            [&](QDialog* dialog) {
                check(dialog->findChild<QLabel*>("currentStorageDirectory")->text().contains(QDir::toNativeSeparators(sourceBefore)),
                    "storage settings show the real current directory");
                dialog->findChild<QLineEdit*>("storageTargetDirectory")->setText(occupied.path());
                dialog->findChild<QPushButton*>("startStorageMigration")->click();
                check(dialog->isVisible() && dialog->findChild<QLabel*>("storageMigrationHint")->text().contains(QStringLiteral("不是空目录"))
                    && database.dataDirectory() == sourceBefore && keep.exists(), "one-click migration refuses a nonempty target without closing or changing data");
                check(window.maintenanceRequest("quit-for-update").value("code").toString()=="busy",
                    "background update preserves active dialogs instead of dismissing them");
                check(dialog->grab().save(QDir(outputDirectory).filePath("Nocturne-storage-directory.png")), "storage settings UI screenshot saves");
                dialog->reject();
            });
    }
    QTemporaryDir files;
    const QString path = files.filePath("project.md");
    QDir().mkpath(files.filePath("images"));
    QImage sourceImage(4, 4, QImage::Format_ARGB32);
    sourceImage.fill(Qt::cyan);
    check(sourceImage.save(files.filePath("images/a.png")), "document image fixture saves");
    const QByteArray original = QByteArray::fromHex("efbbbf")
        + "---\r\ncustom: exact\r\n---\r\n# Source\r\n\r\n![image](images/a.png)\r\n\r\nalpha\r\n";
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "source fixture opens");
    file.write(original);
    file.close();
    QString html, plain;
    QByteArray bytes;
    check(DocumentImporter::readDocument(path, &html, &plain, &bytes, &error), "source fixture parses");
    bool skipped = false;
    const auto raw = SourceFile::read(path);
    const auto linkedId = database.linkNote(
        raw->path, raw->hash, "md", QStringLiteral("外部源码回归"), html, plain, 0, &skipped, &error, &bytes);
    check(linkedId > 0, "linked note creates");
    open(QStringLiteral("外部源码回归"));
    check(body->currentIndex() == 1 && !source->isReadOnly(),
        "external documents open in editable source mode");
    source->moveCursor(QTextCursor::End);
    source->insertPlainText("new line\n");
    check(window.findChild<QLabel*>("wordCount")->text()
              == QStringLiteral("%1 字符").arg(source->toPlainText().size()),
          "while writing source text the count tracks the current editor, not the stale preview");
    check(window.maintenanceRequest("save").value("ok").toBool(),"background save flushes pending source edits before autosave");
    settle(1400);
    auto saved = SourceFile::read(path, &error);
    check(saved && saved->bytes.startsWith(original) && saved->bytes.endsWith("new line\r\n"),
        "real autosave preserves BOM, CRLF, front matter and relative images");
    const QByteArray external = original + "external author\r\n";
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "external author opens source");
    file.write(external);
    file.close();
    source->insertPlainText("my unsaved text\n");
    settle(1400);
    check(SourceFile::read(path)->bytes == external, "main window does not overwrite changed external file");
    check(source->toPlainText().contains("my unsaved text") && !store.drafts().isEmpty(),
        "conflicting edits remain visible and in recovery drafts");
    const auto refused=window.maintenanceRequest("quit-for-update");
    check(!refused.value("ok").toBool()&&refused.value("code").toString()=="save_failed"
            &&source->toPlainText().contains("my unsaved text"),"background update refuses to exit on a real source conflict");
    window.findChild<QAction*>("quitApplicationAction")->trigger();
    check(window.isVisible() && source->toPlainText().contains("my unsaved text"),
        "normal quit refuses to exit while source changes cannot be saved");
    modal(
        "sourceConflictDialog", [&] { window.findChild<QToolButton*>("compareSourceButton")->click(); },
        [&](QDialog* dialog) { dialog->findChild<QPushButton*>("sourceAdoptExternalButton")->click(); });
    check(source->toPlainText().contains("external author")
            && !source->toPlainText().contains("my unsaved text"),
        "adopting external content is explicit");
    check(!store.drafts().isEmpty(), "adoption retains the user's earlier draft");
    modal("nocturneMessageDialog", [&] { window.findChild<QToolButton*>("preserveSourceButton")->click(); },
        [&](QDialog* dialog) { dialog->findChild<QPushButton*>("messageButton_16384")->click(); });
    const auto savedPath = database.linkedSource(linkedId)->sourcePath;
    check(savedPath != path && ManagedStorage(database).containing(savedPath)
        && QFileInfo::exists(QDir(QFileInfo(savedPath).absolutePath()).filePath("images/a.png")),
        "source-bar conversion saves document and relative image");
    source->moveCursor(QTextCursor::End);
    source->insertPlainText("managed edit\n");
    settle(1400);
    check(SourceFile::read(path)->bytes == external && SourceFile::read(savedPath)->text.contains("managed edit"),
        "managed edits change the saved copy and preserve the original");
    const auto managedBackup = BackupManager(database.dataDirectory()).create(BackupKind::Manual);
    check(managedBackup.success, "managed document backup creates");
    const auto savedImage = QDir(QFileInfo(savedPath).absolutePath()).filePath("images/a.png");
    check(QFile::remove(savedImage), "remove only the isolated managed image before recovery");
    modal("recoveryDialog", [&] { window.findChild<QAction*>("recoveryAction")->trigger(); },
        [&](QDialog* dialog) {
            modal("nocturneFileDialog", [&] { dialog->findChild<QPushButton*>("recoveryBackupTab")->click(); },
                [&](QDialog* picker) {
                    auto* files = qobject_cast<QFileDialog*>(picker);
                    files->setDirectory(managedBackup.directory);
                    files->selectFile("notebook.sqlite3");
                    QTimer::singleShot(150, files, [files] {
                        if (auto* name = files->findChild<QLineEdit*>("fileNameEdit")) name->setText("notebook.sqlite3");
                        QMetaObject::invokeMethod(files, "accept", Qt::DirectConnection);
                    });
                });
            auto* list = dialog->findChild<QListWidget*>("recoveryList");
            bool found = false;
            for (int row = 0; row < list->count(); ++row)
                if (list->item(row)->text() == QStringLiteral("外部源码回归")) { list->setCurrentRow(row); found = true; }
            check(found, "backup picker loads the saved document");
            if (!found) { dialog->reject(); return; }
            dialog->findChild<QPushButton*>("recoverCopyButton")->click();
            if (dialog->isVisible()) {
                if (auto* hint = dialog->findChild<QLabel*>("recoveryHint")) std::cerr << "RECOVERY: " << hint->text().left(180).toStdString() << '\n';
                dialog->reject();
            }
        });
    bool recoveredImage = false;
    for (const auto& summary : database.listNoteSummaries(QStringLiteral("外部源码回归（恢复副本）"))) {
        QTextDocument document;
        document.setHtml(database.note(summary.id)->html);
        for (auto block = document.begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat())
                    recoveredImage = QFileInfo::exists(QUrl(it.fragment().charFormat().toImageFormat().name()).toLocalFile());
    }
    check(recoveredImage, "recovery center restores managed document images from the library backup");
    check(QFile::copy(QDir(managedBackup.directory).filePath(QDir(database.dataDirectory()).relativeFilePath(savedImage)), savedImage),
        "restore the isolated source image for remaining workflows");
    check(files.remove(), "remove isolated original documents and images");
    const auto internalId = database.createNote(QStringLiteral("检索与航迹回归"),
        "<h1>Plan</h1><p><b>alpha</b> alpha</p>", "Plan\nalpha alpha", &error);
    open(QStringLiteral("检索与航迹回归"));
    check(body->currentIndex() == 0, "internal note uses rich editor");
    open(QStringLiteral("外部源码回归"));
    auto* noteTree = window.findChild<NotebookTree*>("noteList");
    for (int row = 0; row < noteTree->count(); ++row)
        if (!noteTree->item(row)->isFolder() && noteTree->item(row)->data(Qt::UserRole).toLongLong() == linkedId)
            noteTree->setCurrentRow(row);
    settle();
    check(source->toPlainText().contains("managed edit") && !source->isReadOnly(),
        "saved document remains editable after deleting originals");
    open(QStringLiteral("检索与航迹回归"));
    std::cerr << "WORKSPACE UI stage: find, history, recovery\n";
    window.findChild<QAction*>("replaceNoteAction")->trigger();
    window.findChild<QLineEdit*>("findQuery")->setText("alpha");
    window.findChild<QLineEdit*>("replaceText")->setText("beta");
    window.findChild<QPushButton*>("replaceAllButton")->click();
    check(editor->toPlainText().count("beta") == 2 && !editor->toPlainText().contains("alpha"),
        "replace all affects this document");
    editor->undo();
    check(editor->toPlainText().count("alpha") == 2, "replace all undoes in one step");
    window.findChild<QFrame*>("findBar")->hide();
    settle(1200);
    modal(
        "historyDialog", [&] { window.findChild<QAction*>("historyAction")->trigger(); },
        [&](QDialog* dialog)
        {
            check(dialog->findChild<QListWidget*>("versionList")->count() > 0,
                "history exposes actual saved states");
            check(dialog->grab().save(QDir(outputDirectory).filePath("Nocturne-history.png")),
                "history screenshot saves");
            dialog->accept();
        });
    const auto removed = database.createNote(
        QStringLiteral("待恢复样例"), "<p>recover this body</p>", "recover this body", &error);
    database.softDeleteNote(removed, &error);
    modal(
        "recoveryDialog", [&] { window.findChild<QAction*>("recoveryAction")->trigger(); },
        [&](QDialog* dialog)
        {
            auto* list = dialog->findChild<QListWidget*>("recoveryList");
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->data(Qt::UserRole).toLongLong() == removed)
                    list->setCurrentRow(i);
            dialog->findChild<QPushButton*>("recoverNoteButton")->click();
        });
    check(database.note(removed) && database.note(removed)->plainText == "recover this body",
        "recovery restores selected note without replacing the library");
    open(QStringLiteral("检索与航迹回归"));
    auto snapshot = store.snapshot(internalId);
    const auto templateId = store.saveTemplate(QStringLiteral("复盘模板"), *snapshot, &error);
    check(templateId > 0, "template fixture saves");
    modal(
        "templateDialog", [&] { window.findChild<QAction*>("templatesAction")->trigger(); },
        [&](QDialog* dialog)
        {
            dialog->findChild<QListWidget*>("templateList")->setCurrentRow(0);
            dialog->findChild<QPushButton*>("useTemplateButton")->click();
        });
    check(database.listNoteSummaries(QStringLiteral("复盘模板")).size() == 1,
        "template creates a separate note");
    open(QStringLiteral("检索与航迹回归"));
    QTextCursor selection = editor->document()->find("alpha");
    editor->setTextCursor(selection);
    editor->captureRequested();
    settle(250);
    StickyNoteWindow* captured = nullptr;
    for (auto* widget : QApplication::topLevelWidgets())
        if (auto* sticky = qobject_cast<StickyNoteWindow*>(widget);
            sticky && store.captureSource(sticky->noteId()))
            captured = sticky;
    check(captured != nullptr, "selection creates a sourced sticky");
    if (captured)
    {
        auto* sourceAction = captured->findChild<QAction*>("stickySourceAction");
        check(sourceAction != nullptr, "sticky has a source return action");
        if (sourceAction)
            sourceAction->trigger();
        delete captured;
    }
    check(editor->toPlainText().contains("alpha"), "capture retains source note content");
    std::cerr << "WORKSPACE UI stage: MCP scope\n";
    QTemporaryDir exchangeRoot;
    auto handoff = AiExchange::create(database, { internalId }, exchangeRoot.path(), false, true);
    check(handoff.error.isEmpty() && handoff.noteCount == 1, "handoff includes selected note only");
    const auto session = AiExchange::readSession(handoff.manifestPath);
    const auto entry = session.value("notes").toArray().first().toObject();
    const QJsonObject idArg { { "id", QString::number(internalId) } };
    check(!AiExchange::callTool(handoff.manifestPath, "read_note", idArg).value("isError").toBool(),
        "MCP reads allowed note");
    check(AiExchange::callTool(handoff.manifestPath, "read_note", { { "id", QString::number(linkedId) } })
              .value("isError")
              .toBool(),
        "MCP rejects another project's note");
    check(AiExchange::callTool(handoff.manifestPath, "propose_edit",
              { { "id", QString::number(internalId) }, { "expected_hash", "stale" },
                  { "markdown", "not applied" } })
              .value("isError")
              .toBool(),
        "MCP rejects stale proposal version");
    const auto before = database.note(internalId)->contentHash;
    check(!AiExchange::callTool(handoff.manifestPath, "propose_edit",
              { { "id", QString::number(internalId) }, { "expected_hash", entry.value("exportHash") },
                  { "markdown", "# Updated\n\nReviewed AI content" } })
              .value("isError")
              .toBool(),
        "MCP queues a valid proposal");
    check(database.note(internalId)->contentHash == before, "proposing edits does not write notes");
    QSettings().setValue("ai/lastSession", handoff.manifestPath);
    modal(
        "aiHandoffDialog", [&] { window.findChild<QAction*>("aiHandoffAction")->trigger(); },
        [&](QDialog* dialog)
        {
            dialog->findChild<QListWidget*>("proposalList")->setCurrentRow(0);
            dialog->findChild<QPushButton*>("applyProposalButton")->click();
            dialog->accept();
        });
    check(database.note(internalId)->plainText.contains("Reviewed AI content"),
        "confirmed proposal follows the normal save path");
    QProcess mcp;
    mcp.start(QDir(QCoreApplication::applicationDirPath()).filePath("Nocturne.exe"),
        { "--mcp", "--session", handoff.manifestPath });
    check(mcp.waitForStarted(5000), "real MCP subprocess starts");
    auto request = [&](int requestId, const QString& method, const QJsonObject& params)
    {
        mcp.write(QJsonDocument(QJsonObject { { "jsonrpc", "2.0" }, { "id", requestId }, { "method", method },
                                    { "params", params } })
                      .toJson(QJsonDocument::Compact)
            + '\n');
        mcp.waitForBytesWritten(1000);
        QByteArray response;
        for (int attempt = 0; attempt < 20 && !response.contains('\n'); ++attempt)
        {
            mcp.waitForReadyRead(250);
            response += mcp.readAllStandardOutput();
        }
        return QJsonDocument::fromJson(response.trimmed()).object();
    };
    const auto initialized = request(1, "initialize",
        { { "protocolVersion", "2025-11-25" }, { "capabilities", QJsonObject {} },
            { "clientInfo", QJsonObject { { "name", "NocturneTest" }, { "version", "1" } } } });
    check(initialized.value("result").toObject().value("serverInfo").toObject().value("name").toString()
            == "Nocturne",
        "MCP initialize returns a real protocol response");
    check(request(2, "tools/list", {}).value("result").toObject().value("tools").toArray().size() == 6,
        "MCP exposes its bounded tool set");
    check(AiExchange::setActive(handoff.manifestPath, false, &error), "user can revoke sharing");
    check(mcp.waitForFinished(3500), "revoking sharing releases the MCP subprocess");
    if (mcp.state() != QProcess::NotRunning)
    {
        mcp.kill();
        mcp.waitForFinished();
    }
    check(AiExchange::callTool(handoff.manifestPath, "read_note", idArg).value("isError").toBool(),
        "revoked sharing rejects further reads");
    const auto limitedId = database.createNote(QStringLiteral("选区共享回归"),
        "<p>TOP_SECRET</p><p>PUBLIC_SECTION</p><p>BOTTOM_SECRET</p>",
        "TOP_SECRET\nPUBLIC_SECTION\nBOTTOM_SECRET", &error);
    open(QStringLiteral("选区共享回归"));
    const auto range = editor->document()->find("PUBLIC_SECTION");
    HandoffSelection limited;
    limited.noteId = limitedId;
    limited.start = range.selectionStart();
    limited.end = range.selectionEnd();
    limited.markdown = "PUBLIC_SECTION";
    limited.noteHash = database.note(limitedId)->contentHash;
    const auto selectedHandoff
        = AiExchange::create(database, { limitedId }, exchangeRoot.path(), false, true, limited);
    check(selectedHandoff.error.isEmpty(), "selected-range handoff creates");
    const auto selectedSession = AiExchange::readSession(selectedHandoff.manifestPath);
    const auto selectedEntry = selectedSession.value("notes").toArray().first().toObject();
    const auto selectedRead = AiExchange::callTool(
        selectedHandoff.manifestPath, "read_note", { { "id", QString::number(limitedId) } });
    const auto selectedText
        = selectedRead.value("content").toArray().first().toObject().value("text").toString();
    check(selectedText.contains("PUBLIC_SECTION") && !selectedText.contains("TOP_SECRET")
            && !selectedText.contains("BOTTOM_SECRET") && selectedSession.value("todos").toArray().isEmpty(),
        "selection sharing excludes neighboring text and unselected todos");
    AiExchange::callTool(selectedHandoff.manifestPath, "propose_edit",
        { { "id", QString::number(limitedId) }, { "expected_hash", selectedEntry.value("exportHash") },
            { "markdown", "REVISED_SECTION" } });
    QSettings().setValue("ai/lastSession", selectedHandoff.manifestPath);
    modal(
        "aiHandoffDialog", [&] { window.findChild<QAction*>("aiHandoffAction")->trigger(); },
        [&](QDialog* dialog)
        {
            dialog->findChild<QListWidget*>("proposalList")->setCurrentRow(0);
            dialog->findChild<QPushButton*>("applyProposalButton")->click();
            dialog->accept();
        });
    const auto limitedAfter = database.note(limitedId)->plainText;
    check(limitedAfter.contains("TOP_SECRET") && limitedAfter.contains("BOTTOM_SECRET")
            && limitedAfter.contains("REVISED_SECTION") && !limitedAfter.contains("PUBLIC_SECTION"),
        "confirmed selection proposal preserves surrounding paragraphs");
    AiExchange::setActive(selectedHandoff.manifestPath, false);
    std::cerr<<"WORKSPACE UI stage: persistent memory library\n";
    MemoryLibraryStore memory(database);
    auto library=memory.ensureCodexLibrary(&error);
    check(library.has_value(),"codex memory group creates with entry, project and knowledge documents");
    if(library) {
        const auto root=library->rootId;
        qint64 projectSection=0,knowledgeSection=0,shelfSection=0;
        for(const auto& f:database.listFolders())if(f.parentId==root){
            if(f.name==QStringLiteral("项目"))projectSection=f.id;
            if(f.name==QStringLiteral("知识库"))knowledgeSection=f.id;
            if(f.name==QStringLiteral("资料架"))shelfSection=f.id;
        }
        check(projectSection>0&&knowledgeSection>0&&shelfSection>0,"memory library provides project, shelf and knowledge sections");
        const auto noteCount=database.listNoteSummaries().size();
        check(memory.ensureCodexLibrary(&error)->rootId==root&&database.listNoteSummaries().size()==noteCount,"memory provisioning is idempotent");
        auto data=[](const QJsonObject& result){return QJsonDocument::fromJson(result.value("content").toArray().first().toObject().value("text").toString().toUtf8()).object();};
        auto call=[&](const QString& name,const QJsonObject& args=QJsonObject{}){return MemoryLibraryMcp::callTool(database,library->id,name,args);};
        check(call("read_guide").value("isError").toBool(),"new memory group starts unshared");
        check(memory.setEnabled(library->id,true,&error),"explicit sharing enables the group");
        {
            const auto guide=data(call("read_guide"));
            check(guide.value("registration").toObject().value("version").toInt()==3,
                "MCP advertises the three-section classification contract");
            const auto reference=data(call("create_group",{{"name","external pixel tutorial"},{"parent_id",QString::number(shelfSection)}}));
            const auto referenceId=reference.value("group").toObject().value("id").toString();
            check(!referenceId.isEmpty()&&reference.value("group").toObject().value("parent_id")==QString::number(shelfSection),
                "current MCP creates a resource topic under the shelf");
            check(call("propose_project_update",{{"folder_id",referenceId},{"stage","completed"},{"expected_hash","invalid"},
                {"evidence_id","0"},{"next_action",""},{"blocker",""}}).value("isError").toBool(),
                "reference material cannot become a project progress proposal");
        }
        {
            const auto created=data(call("create_group",{{"name",QStringLiteral("MCP 调研资料")},{"parent_id",QString::number(projectSection)}}));
            const auto group=created.value("group").toObject().value("id").toString();
            check(created.value("created").toBool()&&!group.isEmpty(),"MCP creates a document group inside the authorized library");
            const auto repeated=data(call("create_group",{{"name",QStringLiteral("MCP 调研资料")},{"parent_id",QString::number(projectSection)}}));
            check(!repeated.value("created").toBool()&&repeated.value("group").toObject().value("id")==group,
                "repeat group creation reuses identity");
            check(call("create_group",{{"name","outside"},{"parent_id","0"}}).value("isError").toBool()
                &&call("create_group",{{"name",42},{"parent_id",QString::number(projectSection)}}).value("isError").toBool(),"MCP refuses outside parents and malformed group parameters");
            const auto beforeClassification=database.listFolders().size();
            check(call("create_group",{{"name","missing parent"}}).value("isError").toBool()
                &&call("create_group",{{"name","root clutter"},{"parent_id",QString::number(root)}}).value("isError").toBool(),
                "MCP requires a classified parent and refuses groups directly under the library root");
            check(call("import_folder",{{"root",database.dataDirectory()}}).value("isError").toBool()
                &&database.listFolders().size()==beforeClassification,"missing classification creates no folders or file copies");
            check(!memory.createGroup(library->id,"core root clutter",root,&error),"core registration enforces hierarchy even without MCP schema validation");
            const auto knowledge=data(call("create_group",{{"name","reusable research methods"},{"parent_id",QString::number(knowledgeSection)}}));
            check(knowledge.value("group").toObject().value("parent_id")==QString::number(knowledgeSection),
                "reusable knowledge can be filed separately from project material");
            QTemporaryDir documents;
            const auto directory=documents.filePath("research");
            QDir().mkpath(directory+"/detail"); QDir().mkpath(directory+"/images");
            auto write=[](const QString& path,const QByteArray& value){QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(value)==value.size();};
            const auto original=QByteArray("# Research\n\nMCP_RESEARCH_ORIGINAL\n\n![figure](images/figure.png)\n");
            write(directory+"/overview.md",original); write(directory+"/detail/plan.txt","MCP_RESEARCH_PLAN");
            write(directory+"/original.bin","retained-attachment");
            QImage figure(12,12,QImage::Format_RGB32);figure.fill(Qt::cyan);figure.save(directory+"/images/figure.png");
            const QJsonObject args{{"root",directory},{"parent_id",group},{"storage","managed"}};
            const auto imported=data(call("import_folder",args));
            check(imported.value("status")=="completed"&&imported.value("imported").toInt()==2
                &&imported.value("storage")=="managed", "MCP imports a folder as an editable managed copy");
            const auto path=imported.value("path").toString();
            check(!path.isEmpty()&&path.startsWith(database.dataDirectory())&&QFileInfo(path+"/images/figure.png").isFile()
                &&QFileInfo(path+"/original.bin").isFile(),"document copy retains images and unsupported attachments");
            const auto importedId=imported.value("group").toObject().value("id").toString().toLongLong();
            const auto importedNotes=database.listNoteSummaries({},nullptr,importedId);
            check(importedNotes.size()==2&&memory.containsFolder(library->id,importedId),"imported documents remain in the requested shared subtree");
            if(importedId>0&&!path.isEmpty()){
                write(path+"/overview.md","# User edited copy\nMCP_EDITED_COPY\n");
                const auto repeat=data(call("import_folder",args));
                check(repeat.value("group").toObject().value("id")==imported.value("group").toObject().value("id")
                    &&database.listNoteSummaries({},nullptr,importedId).size()==2,"repeat folder import keeps group and document identities");
                QFile file(directory+"/overview.md");
                check(file.open(QIODevice::ReadOnly)&&file.readAll()==original,"importing and editing a managed copy preserves originals");file.close();
                check(QDir(directory).removeRecursively(),"remove isolated original to test independent archive");
                check(data(call("import_folder",args)).value("status")=="completed"
                    &&QFileInfo(path+"/images/figure.png").isFile(),"repeat import uses saved content even after the original folder is gone");
            }
            check(call("import_folder",{{"root",documents.path()},{"parent_id","0"},{"storage","managed"}}).value("isError").toBool()
                &&call("import_folder",{{"root",documents.path()},{"parent_id",QString::number(projectSection)},{"storage","move"}}).value("isError").toBool(),"MCP refuses scope expansion and unsupported storage modes");
            const auto listed=data(call("list_groups"));
            check(listed.value("root").toObject().value("id")==QString::number(root)
                &&listed.value("groups").toArray().size()>=3,"MCP lists the authorized group tree for subsequent imports");
            const auto forbidden=database.createFolder("private research",&error);
            const auto privatePath=documents.filePath("private");QDir().mkpath(privatePath);
            write(privatePath+"/secret.md","PRIVATE_RESEARCH_KEEP");
            const auto foreignFolder=database.ensureLinkedFolder(privatePath,"private",forbidden,&error);
            check(foreignFolder>0&&call("import_folder",{{"root",privatePath},{"parent_id",group},{"storage","linked"}}).value("isError").toBool(),
                "MCP cannot reuse a linked folder outside its authorized library");
            check(call("import_folder",{{"root",database.dataDirectory()},{"parent_id",QString::number(projectSection)},{"storage","managed"}}).value("isError").toBool(),"MCP refuses recursive imports of its own database");
            const auto folderCount=database.listFolders().size();
            check(call("import_folder",{{"root",documents.filePath("missing")},{"parent_id",QString::number(projectSection)}}).value("isError").toBool()
                &&database.listFolders().size()==folderCount,"invalid sources do not leave empty document groups");
            const auto partialPath=documents.filePath("partial");QDir().mkpath(partialPath);
            write(partialPath+"/good.md","# Valid document\nMCP_PARTIAL_VALID\n");
            write(partialPath+"/large.txt",QByteArray(8*1024*1024+1,'x'));
            const auto partial=data(call("import_folder",{{"root",partialPath},{"parent_id",group}}));
            check(partial.value("status")=="partial"&&partial.value("imported").toInt()==1
                &&partial.value("error_count").toInt()==1&&!partial.value("errors").toArray().isEmpty(),
                "MCP reports partial imports with bounded concrete errors rather than claiming completion");
            const auto moving=data(call("create_group",{{"name","moving import target"},{"parent_id",QString::number(projectSection)}})).value("group").toObject().value("id").toString().toLongLong();
            const auto racePath=documents.filePath("moving-scope");QDir().mkpath(racePath);
            write(racePath+"/scope.md","RACE_BOUNDARY_MUST_NOT_WRITE");
            DocumentImporter racing({racePath},moving,nullptr,true);
            racing.setLibraryScope(library->id);
            bool moved=false;
            QObject::connect(&racing,&DocumentImporter::progress,&window,[&](int,int,const QString&){
                if(!moved){moved=database.moveFolder(moving,0,&error);}
            },Qt::DirectConnection);
            racing.runWithDatabase(database);
            check(moved&&racing.imported==0&&!racing.errors.isEmpty()
                &&database.listNoteSummaries("RACE_BOUNDARY_MUST_NOT_WRITE").isEmpty(),
                "every import write rechecks scope after a target group moves outside the shared library");
            database.moveFolder(moving,projectSection,&error);
        }
        {
            QTemporaryDir linkedIndex;
            const auto path=linkedIndex.filePath("search.md");
            auto writeIndex=[&](const QByteArray& bytes){QFile file(path);check(file.open(QIODevice::WriteOnly),"search index source opens");file.write(bytes);};
            writeIndex("INDEX_BEFORE");
            auto raw=SourceFile::read(path,&error);QString html,plain;
            DocumentImporter::renderDocument(raw->text,"md",linkedIndex.path(),&html,&plain);
            bool skipped=false;
            const auto indexed=database.linkNote(path,raw->hash,"md","linked index",html,plain,projectSection,&skipped,&error,&raw->bytes);
            writeIndex("INDEX_AFTER_UNIQUE");
            check(data(call("read_note",{{"id",QString::number(indexed)}})).value("markdown").toString().contains("INDEX_AFTER_UNIQUE"),"source reading sees changed text before refresh");
            const auto found=data(call("search_notes",{{"query","INDEX_AFTER_UNIQUE"}})).value("notes").toArray();
            check(found.size()==1&&found.first().toObject().value("id").toString()==QString::number(indexed),"MCP search refreshes changed linked text without the main window");
            const auto revision=database.note(indexed)->bodyRevision;
            call("search_notes",{{"query","INDEX_AFTER_UNIQUE"}});
            check(database.note(indexed)->bodyRevision==revision,"unchanged searches do not write another note revision");
            QFile::rename(path,path+".missing");
            const auto missing=data(call("search_notes",{{"query","INDEX_AFTER_UNIQUE"}}));
            check(missing.value("notes").toArray().size()==1&&!missing.value("refresh_errors").toArray().isEmpty(),"missing linked sources retain cached search text and report unavailable refresh");
            QFile::rename(path+".missing",path);
            check(database.moveNoteToFolder(indexed,0,&error),"search fixture moves outside sharing");
            writeIndex("INDEX_OUTSIDE_UNIQUE");
            check(data(call("search_notes",{{"query","INDEX_OUTSIDE_UNIQUE"}})).value("notes").toArray().isEmpty()&&database.note(indexed)->bodyRevision==revision,"search does not refresh or read notes outside the shared group");
            database.moveNoteToFolder(indexed,projectSection,&error);database.softDeleteNote(indexed,&error);
            check(data(call("search_notes",{{"query","INDEX_OUTSIDE_UNIQUE"}})).value("notes").toArray().isEmpty()&&!database.note(indexed),"search never restores deleted linked notes");
        }
        const auto extra=database.createNote(QStringLiteral("记忆搜索样本"),"<p>MEMORY_ALLOWED</p>","MEMORY_ALLOWED",&error,root);
        check(call("read_note",{{"id",QString::number(internalId)}}).value("isError").toBool(),"persistent MCP cannot read notes in another group");
        check(data(call("search_notes",{{"query","TOP_SECRET"}})).value("notes").toArray().isEmpty(),"persistent search excludes other group content");
        auto read=data(call("read_note",{{"id",QString::number(extra)}}));
        check(read.value("markdown").toString().contains("MEMORY_ALLOWED"),"persistent reads include newly added group notes without re-export");
        database.updateNote(extra,QStringLiteral("记忆搜索样本"),"<p>MEMORY_UPDATED</p>","MEMORY_UPDATED",&error);
        auto updated=data(call("read_note",{{"id",QString::number(extra)}}));
        check(updated.value("expected_hash")!=read.value("expected_hash")&&updated.value("markdown").toString().contains("MEMORY_UPDATED"),"persistent reads use the current saved document");
        {
            MetadataStore attributes(database);
            check(attributes.setAttributes({ItemKind::Note,extra},{WorkStage::Completed,MaterialPurpose::Knowledge},&error),"note attributes save independently from MCP text");
            attributes.setRelation({ItemKind::Note,extra},{ItemKind::Note,internalId},true,&error);
            attributes.setRelation({ItemKind::Note,extra},{ItemKind::Folder,projectSection},true,&error);
            const auto catalogRead=data(call("read_note",{{"id",QString::number(extra)}}));
            check(catalogRead.value("attributes").toObject().value("stage")=="completed"&&catalogRead.value("attributes").toObject().value("purpose")=="knowledge","MCP exposes effective note classification");
            check(catalogRead.value("expected_hash")==updated.value("expected_hash"),"classification changes do not invalidate a text version");
            const auto related=catalogRead.value("related").toArray();
            check(related.size()==1&&related.first().toObject().value("id").toString()==QString::number(projectSection),"MCP relations omit targets outside the current library");
        }
        check(call("propose_edit",{{"id",QString::number(extra)},{"expected_hash",read.value("expected_hash")},{"markdown","stale"}}).value("isError").toBool(),"persistent MCP rejects stale document proposals");
        const auto beforeProposal=database.note(extra)->html;
        const auto queued=data(call("propose_edit",{{"id",QString::number(extra)},{"expected_hash",updated.value("expected_hash")},{"markdown","# Confirmed\n\nMEMORY_REVIEWED"}}));
        check(!queued.value("proposal_id").toString().isEmpty()&&database.note(extra)->html==beforeProposal,"memory suggestions queue without modifying notes");
        auto overview=data(call("read_overview"));
        check(overview.value("projects").toArray().size()==1,"memory overview reads the single project record");
        const auto project=overview.value("projects").toArray().first().toObject();
        check(project.value("stale").toBool(),"generated starter progress stays unconfirmed until reviewed");
        auto confirmed=memory.projects(library->id).first();confirmed.evidenceId=database.listNoteSummaries({},nullptr,confirmed.folderId).first().id;
        check(memory.saveProject(library->id,confirmed,&error)&&!memory.projects(library->id).first().stale,"explicit project confirmation records a valid evidence fingerprint");
        database.updateNote(confirmed.evidenceId,"项目说明","<p>evidence changed</p>","evidence changed",&error);
        check(data(call("read_overview")).value("projects").toArray().first().toObject().value("stale").toBool(),"changed evidence marks project progress as needing an update");
        const auto projectNow=data(call("read_overview")).value("projects").toArray().first().toObject();
        check(!call("propose_project_update",{{"folder_id",projectNow.value("folder_id")},{"expected_hash",projectNow.value("expected_hash")},{"stage",QStringLiteral("待验收")},{"next_action",QStringLiteral("检查依据")},{"blocker",""},{"evidence_id",projectNow.value("evidence_id")}}).value("isError").toBool(),"AI can submit a sourced progress proposal");
        check(call("read_image",{{"id",QString::number(extra)},{"asset_id","not-shared"}}).value("isError").toBool(),"memory images default to inaccessible");
        {
            QTemporaryDir imagesFolder;
            const QString allowedPath=QDir(database.dataDirectory()).filePath("attachments/memory-allowed.png");QDir().mkpath(QFileInfo(allowedPath).absolutePath());
            QImage fixture(32,32,QImage::Format_RGB32);fixture.fill(Qt::cyan);check(fixture.save(allowedPath),"allowed image fixture writes");
            const QString forbiddenPath=imagesFolder.filePath("private.png");fixture.save(forbiddenPath);
            const auto imageNote=database.createNote("Memory images",QStringLiteral("<p><img src='%1'/><img src='%2'/></p>").arg(QUrl::fromLocalFile(allowedPath).toString(),QUrl::fromLocalFile(forbiddenPath).toString()),"image fixture",&error,root);
            check(memory.setImagesEnabled(library->id,true,&error),"user explicitly allows referenced images");
            const auto images=data(call("read_note",{{"id",QString::number(imageNote)}})).value("assets").toArray();
            check(images.size()==1,"image enumeration excludes references outside permitted locations");
            if(images.size()==1){const auto image=call("read_image",{{"id",QString::number(imageNote)},{"asset_id",images.first().toObject().value("asset_id")}});check(image.value("content").toArray().first().toObject().value("type")=="image","scoped image tool returns actual pixels");}
            memory.setImagesEnabled(library->id,false,&error);
            database.softDeleteNote(imageNote,&error);
        }
        // Permission changes above invalidate older proposals; regenerate one for UI review.
        for(const auto& pending:memory.proposals(library->id))memory.finishProposal(pending.toObject().value("proposalId").toString(),"rejected",&error);
        auto currentRead=data(call("read_note",{{"id",QString::number(extra)}}));
        const auto reviewQueued=data(call("propose_edit",{{"id",QString::number(extra)},{"expected_hash",currentRead.value("expected_hash")},{"markdown","# Confirmed\n\nMEMORY_REVIEWED"}}));
        auto projectRead=data(call("read_overview")).value("projects").toArray().first().toObject();
        call("propose_project_update",{{"folder_id",projectRead.value("folder_id")},{"expected_hash",projectRead.value("expected_hash")},{"stage",QStringLiteral("待验收")},{"next_action",QStringLiteral("检查依据")},{"blocker",""},{"evidence_id",projectRead.value("evidence_id")}});
        const auto paging=database.createNote("Large memory document","<p>"+QString(150000,'A')+"TAIL_MARKER</p>",QString(150000,'A')+"TAIL_MARKER",&error,root);
        const auto firstPage=data(call("read_note",{{"id",QString::number(paging)}}));
        const auto secondPage=data(call("read_note",{{"id",QString::number(paging)},{"offset",firstPage.value("next_offset")}}));
        check(firstPage.value("markdown").toString().size()<=128*1024&&secondPage.value("markdown").toString().contains("TAIL_MARKER"),"large single-line documents can be read completely with bounded pages");
        auto checkpointRead=data(call("read_note",{{"id",QString::number(extra)}}));
        check(!call("checkpoint_note",{{"id",QString::number(extra)},{"expected_hash",checkpointRead.value("expected_hash")}}).value("isError").toBool(),"memory checkpoint records the current source");
        window.findChild<QAction*>("theme_starsea")->trigger();
        modal("memoryLibraryDialog",[&]{window.findChild<QAction*>("memoryLibraryAction")->trigger();},[&](QDialog* dialog){
            auto* list=dialog->findChild<QListWidget*>("memoryProposals");check(list&&list->count()==2,"memory inbox includes document and project suggestions");
            for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole).toString()==reviewQueued.value("proposal_id").toString())list->setCurrentRow(i);
            dialog->findChild<QPushButton*>("applyMemoryProposalButton")->click();
            check(database.note(extra)->plainText.contains("MEMORY_REVIEWED"),"confirmed memory suggestion uses the shared normal save workflow");
            auto* projects=dialog->findChild<QTreeWidget*>("memoryProjects");check(projects&&projects->topLevelItemCount()==1,"project map is visible");
            check(dialog->grab().save(QDir(outputDirectory).filePath("Nocturne-memory-library.png")),"memory library screenshot saves");
            dialog->findChild<QPushButton*>("copyMemoryCodexConfigButton")->click();check(QApplication::clipboard()->text().contains("--library")&&QApplication::clipboard()->text().contains(library->id),"persistent MCP configuration uses the stable library identifier");dialog->accept();
        });
        check(memory.proposal(reviewQueued.value("proposal_id").toString()).isEmpty(),"reviewed proposal leaves the pending inbox");
        check(data(call("read_changes",{{"id",QString::number(extra)}})).value("diff").toString().contains("MEMORY_REVIEWED"),"memory changes compare against the recorded checkpoint");
        modal("memoryLibraryDialog",[&]{window.findChild<QAction*>("memoryLibraryAction")->trigger();},[&](QDialog* dialog){auto* list=dialog->findChild<QListWidget*>("memoryProposals");list->setCurrentRow(0);dialog->findChild<QPushButton*>("applyMemoryProposalButton")->click();dialog->accept();});
        check(memory.projects(library->id).first().stage==QStringLiteral("待验收")&&!memory.projects(library->id).first().stale,"reviewed progress update changes its single authoritative record and refreshes confirmation");
        auto latestProject=data(call("read_overview")).value("projects").toArray().first().toObject();
        const auto progressQueue=data(call("propose_project_update",{{"folder_id",latestProject.value("folder_id")},{"expected_hash",latestProject.value("expected_hash")},{"stage",QStringLiteral("继续验收")},{"next_action","verify"},{"blocker",""},{"evidence_id",latestProject.value("evidence_id")}}));
        const auto projectPending=memory.proposal(progressQueue.value("proposal_id").toString());
        database.updateNote(projectPending.value("evidence_id").toString().toLongLong(),"项目说明","<p>evidence changed again</p>","evidence changed again",&error);
        check(!MemoryLibraryMcp::validateProposal(database,projectPending,&error),"further changes invalidate progress suggestions even when a project was already stale");
        latestProject=data(call("read_overview")).value("projects").toArray().first().toObject();
        check(call("propose_project_update",{{"folder_id",latestProject.value("folder_id")},{"expected_hash",latestProject.value("expected_hash")},{"stage","done"},{"next_action",""},{"blocker",""},{"evidence_id",QString::number(extra)}}).value("isError").toBool(),"progress evidence must belong to that project, not a sibling library document");
        auto fresh=data(call("read_note",{{"id",QString::number(extra)}}));
        auto movedProposal=data(call("propose_edit",{{"id",QString::number(extra)},{"expected_hash",fresh.value("expected_hash")},{"markdown","must not be applied"}}));
        database.moveNoteToFolder(extra,0,&error);
        check(call("read_note",{{"id",QString::number(extra)}}).value("isError").toBool()&&!MemoryLibraryMcp::validateProposal(database,memory.proposal(movedProposal.value("proposal_id").toString()),&error),"moving a document out immediately revokes reads and pending edits");
        database.moveNoteToFolder(extra,root,&error);
        QProcess memoryProcess;auto env=QProcessEnvironment::systemEnvironment();env.insert("NOCTURNE_ALLOW_TEST_PROFILE","1");memoryProcess.setProcessEnvironment(env);
        memoryProcess.start(QDir(QCoreApplication::applicationDirPath()).filePath("Nocturne.exe"),{"--mcp","--library",library->id,"--data-directory",database.dataDirectory()});
        check(memoryProcess.waitForStarted(5000),"real persistent MCP starts in a UUID test profile");
        auto rpc=[&](int id,const QString& method,const QJsonObject& params){memoryProcess.write(QJsonDocument(QJsonObject{{"jsonrpc","2.0"},{"id",id},{"method",method},{"params",params}}).toJson(QJsonDocument::Compact)+'\n');memoryProcess.waitForBytesWritten(1000);QByteArray bytes;for(int n=0;n<20&&!bytes.contains('\n');++n){memoryProcess.waitForReadyRead(250);bytes+=memoryProcess.readAllStandardOutput();}return QJsonDocument::fromJson(bytes.trimmed()).object();};
        check(rpc(1,"initialize",{{"protocolVersion","2025-11-25"}}).contains("result"),"persistent MCP completes a real handshake");
        check(rpc(2,"tools/list",{}).value("result").toObject().value("tools").toArray().size()==13,"persistent MCP exposes reading and scoped document registration tools");
        const auto protocolGuide=data(rpc(3,"tools/call",{{"name","read_guide"},{"arguments",QJsonObject{}}}).value("result").toObject());
        check(protocolGuide.value("registration").toObject().value("parent_required").toBool()
            &&protocolGuide.value("registration").toObject().value("sections").toArray().size()==3,
            "MCP guide publishes classified parent rules and actual section identifiers");
        {
            QTemporaryDir protocol;
            const auto directory=protocol.filePath("protocol-research");QDir().mkpath(directory);
            QFile source(directory+"/research.md");
            check(source.open(QIODevice::WriteOnly)&&source.write("# Protocol research\nPROTOCOL_IMPORT_NOTE\n")>0,"stdio import source writes");source.close();
            const auto imported=data(rpc(4,"tools/call",{{"name","import_folder"},{"arguments",QJsonObject{{"root",directory},{"parent_id",QString::number(projectSection)}}}}).value("result").toObject());
            const auto folder=imported.value("group").toObject().value("id").toString().toLongLong();
            check(imported.value("status")=="completed"&&imported.value("storage")=="managed"&&folder>0,
                "real stdio MCP imports documents with managed storage by default");
            open(QStringLiteral("记忆搜索样本"));
            auto* editor=window.findChild<NoteEditor*>("noteBodyEditor");
            if (!editor) editor=window.findChild<NoteEditor*>();
            const auto previousText=editor->toPlainText();
            editor->moveCursor(QTextCursor::End);editor->insertPlainText("UNSAVED_IMPORT_REFRESH");
            auto* timer=window.findChild<QTimer*>("libraryIndexRefreshTimer");
            check(timer&&QMetaObject::invokeMethod(timer,"timeout",Qt::DirectConnection)
                &&editor->toPlainText().contains(previousText)&&editor->toPlainText().contains("UNSAVED_IMPORT_REFRESH"),
                "external import refresh never overwrites the current unsaved editor");
            settle(2200);
            auto* filter=window.findChild<QComboBox*>("folderFilter");
            check(filter&&filter->findData(folder)>=0,"main window automatically discovers new MCP folders without restarting");
            check(QDir(directory).removeRecursively(),"remove isolated stdio source");
            const auto found=data(rpc(5,"tools/call",{{"name","search_notes"},{"arguments",QJsonObject{{"query","PROTOCOL_IMPORT_NOTE"}}}}).value("result").toObject()).value("notes").toArray();
            check(found.size()==1,"stdio search reads the imported copy after its original folder is removed");
        }
        check(memory.setEnabled(library->id,false,&error)&&memoryProcess.waitForFinished(3500),"revoking memory sharing ends the background server");
        if(memoryProcess.state()!=QProcess::NotRunning){memoryProcess.kill();memoryProcess.waitForFinished();}
        check(call("read_guide").value("isError").toBool(),"revoked memory prevents all further reads");
        memory.setEnabled(library->id,true,&error);
        check(!MemoryLibraryMcp::validateProposal(database,memory.proposal(movedProposal.value("proposal_id").toString()),&error),"re-enabling sharing never revives old-generation suggestions");
        auto* star=window.findChild<QAction*>("theme_starsea");check(star!=nullptr,"starsea theme is selectable");
        if(star){star->trigger();open(QStringLiteral("00 · 入口指引"));check(window.grab().save(QDir(outputDirectory).filePath("Nocturne-starsea.png")),"starsea main-window screenshot saves");}
    }
    std::cerr << "WORKSPACE UI stage: voice review (microphone remains closed)\n";
    check(VoiceAudio::transcript("log\n{\"text\":\"sample text\",\"tokens\":[]}\n") == "sample text",
        "transcription parser uses structured engine result");
    modal(
        "voiceDialog", [&] { window.findChild<QAction*>("voiceInputAction")->trigger(); },
        [&](QDialog* dialog)
        {
            check(dialog->findChild<QLabel*>("voiceStatus")->text().contains(QStringLiteral("尚未录音")),
                "opening voice UI does not open microphone");
            dialog->findChild<QPlainTextEdit*>("voiceTranscript")
                ->setPlainText(QStringLiteral("这是一段经过校对的语音输入示例。"));
            check(dialog->grab().save(QDir(outputDirectory).filePath("Nocturne-voice.png")),
                "voice UI screenshot saves without recording");
            dialog->findChild<QPushButton*>("newTranscriptNoteButton")->click();
        });
    check(!database.listNoteSummaries(QStringLiteral("经过校对的语音输入示例")).isEmpty(),
        "reviewed transcript can create a note");
    const QString runtimeRoot = qEnvironmentVariable("NOCTURNE_TEST_VOICE_ROOT");
    const QString sample = qEnvironmentVariable("NOCTURNE_TEST_VOICE_SAMPLE");
    if (!runtimeRoot.isEmpty() && QFileInfo::exists(sample))
    {
        std::cerr << "WORKSPACE UI stage: real offline voice pipeline\n";
        const QString destination = QDir(database.dataDirectory()).filePath("voice");
        for (const auto& relative :
            QStringList { "installed.json", "runtime/sherpa-onnx.exe", "runtime/onnxruntime.dll",
                "runtime/onnxruntime_providers_shared.dll", "model/model.int8.onnx", "model/tokens.txt" })
        {
            const QString target = QDir(destination).filePath(relative);
            QDir().mkpath(QFileInfo(target).absolutePath());
            check(QFile::copy(QDir(runtimeRoot).filePath(relative), target),
                "isolated voice runtime file copies");
        }
        bool picker = false, started = false, recognized = false;
        QString lastVoiceStatus;
        QTimer driver, timeout;
        timeout.setSingleShot(true);
        QObject::connect(&driver, &QTimer::timeout, &window,
            [&]
            {
                auto* modal = QApplication::activeModalWidget();
                if (auto* chooser = qobject_cast<QFileDialog*>(modal))
                {
                    if (!picker)
                    {
                        picker = true;
                        chooser->setDirectory(QFileInfo(sample).absolutePath());
                    }
                    // QFileSystemModel loads asynchronously; reassert the explicit file
                    // rather than accepting an empty first-frame selection.
                    chooser->selectFile(QFileInfo(sample).fileName());
                    if (auto* filename = chooser->findChild<QLineEdit*>("fileNameEdit"))
                        filename->setText(sample);
                    QMetaObject::invokeMethod(chooser, "accept", Qt::DirectConnection);
                }
                else if (auto* voice = qobject_cast<QDialog*>(modal);
                    voice && voice->objectName() == "voiceDialog")
                {
                    const QString currentStatus = voice->findChild<QLabel*>("voiceStatus")->text();
                    if (currentStatus != lastVoiceStatus)
                    {
                        lastVoiceStatus = currentStatus;
                        std::cerr << "VOICE STATUS: " << currentStatus.toStdString() << '\n';
                    }
                    if (!started)
                    {
                        started = true;
                        QTimer::singleShot(0, voice,
                            [voice] { voice->findChild<QPushButton*>("chooseAudioButton")->click(); });
                        return;
                    }
                    if (voice->findChild<QPlainTextEdit*>("voiceTranscript")
                            ->toPlainText()
                            .contains(QStringLiteral("研究")))
                    {
                        recognized = true;
                        voice->findChild<QPushButton*>("newTranscriptNoteButton")->click();
                    }
                }
            });
        QObject::connect(&timeout, &QTimer::timeout, &window,
            [&]
            {
                check(false, "offline voice workflow timeout");
                if (QApplication::activeModalWidget())
                    std::cerr << "VOICE MODAL: "
                              << QApplication::activeModalWidget()->objectName().toStdString() << '\n';
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                    dialog->reject();
                if (auto* voice = window.findChild<QDialog*>("voiceDialog"))
                    voice->reject();
            });
        driver.start(50);
        timeout.start(20000);
        window.findChild<QAction*>("voiceInputAction")->trigger();
        driver.stop();
        timeout.stop();
        check(picker && recognized,
            "audio picker, native decoding, optional engine and transcript insertion work end to end");
    }
    {
        StyleLibraryStore styles(database);QString error;const auto library=styles.ensureLibrary(&error);
        const auto id=styles.ensureExample(library,QCoreApplication::applicationDirPath()+"/style-examples/moonbay",&error);
        check(!id.isEmpty(),"style example registers in isolated data only");
        auto* sidebarEntry=window.findChild<QPushButton*>("webLibrarySidebarButton");
        check(sidebarEntry && sidebarEntry->isVisible() && sidebarEntry->text()==QStringLiteral("网页资料库"),
            "web library is directly accessible from the note sidebar");
        if(sidebarEntry) {
            const auto originalHtml=editor->toHtml();
            const auto originalPosition=editor->textCursor().position();
            bool modalSeen=false;
            QTimer modalGuard;
            QObject::connect(&modalGuard,&QTimer::timeout,&window,[&]{
                if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    modalSeen=true;
                    dialog->reject();
                }
            });
            modalGuard.start(30);
            sidebarEntry->click();
            settle();
            modalGuard.stop();
            auto* view=window.findChild<QWidget*>("styleLibraryWorkspace");
            check(!modalSeen && view && view->isVisible() && !view->isWindow(),
                "sidebar opens an embedded workspace without a dialog");
            if(view) {
                check(view->findChild<QListWidget*>("styleProjects")->count()==1,"style project list");
                auto* assets=view->findChild<QListWidget*>("styleAssets");
                auto* tabs=view->findChild<QTabWidget*>("styleTabs");
                check(assets->count()==2,"two generated sample assets");
                check(tabs->count()==4 && tabs->currentIndex()==0,"project opens its webpage directly");
                tabs->setCurrentIndex(2);
                view->findChild<QPlainTextEdit*>("styleProjectDescription")->setPlainText(QStringLiteral("月湾旅记：由两张原创生成图片组成的前端复刻示例。收藏、分类筛选、目的地明细、响应式布局与预览进程退出已通过真实网页验证；本项目不连接后端。"));
                view->findChild<QComboBox*>("styleProjectStage")->setCurrentIndex(2);
                view->findChild<QPushButton*>("saveStyleProject")->click();
                check(styles.project(library,id)->stage==FrontendStage::Ready,"frontend stage saved through actual UI");
                auto* copyPath=view->findChild<QPushButton*>("copyStyleProjectPath");
                check(copyPath!=nullptr,"web projects offer an explicit full-path copy action");
                if(copyPath){
                    copyPath->click();
                    check(QApplication::clipboard()->text()==QDir::toNativeSeparators(styles.project(library,id)->root),
                        "linked project copy action returns its real filesystem path");
                }
                modal("nocturneMessageDialog",[&]{view->findChild<QPushButton*>("preserveStyleProject")->click();},
                    [&](QDialog* dialog){dialog->findChild<QPushButton*>("messageButton_16384")->click();});
                const auto owned=styles.project(library,id);
                const auto storage=owned?ManagedStorage(database).containing(owned->root):std::nullopt;
                const auto readable=view->findChild<QLabel*>("styleProjectStatus")->text();
                check(owned&&storage&&readable.contains(QStringLiteral("网页资料"))&&readable.contains(owned->name)
                    &&!readable.contains(storage->id)&&!readable.contains(owned->root),
                    "managed project location is readable without exposing its internal directory ID");
                if(copyPath&&owned){
                    copyPath->click();
                    check(QApplication::clipboard()->text()==QDir::toNativeSeparators(owned->root)
                        &&QFileInfo(QApplication::clipboard()->text()).isDir(),
                        "managed project copy action preserves the exact usable physical directory");
                    view->findChild<QLineEdit*>("styleProjectTitle")->setText(QStringLiteral("视觉参考 & 页面样例"));
                    view->findChild<QPushButton*>("saveStyleProject")->click();
                    check(view->findChild<QLabel*>("styleProjectStatus")->text().contains(QStringLiteral("视觉参考 & 页面样例"))
                        &&styles.project(library,id)->root==owned->root,
                        "renaming a project updates its readable location without moving the saved files");
                }
                settle(120);
                window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-location.png"));
                window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-library.png"));
                tabs->setCurrentIndex(1);
                assets->setCurrentRow(1);
                check(view->findChild<QLabel*>("styleAssetDetails")->text().contains(assets->currentItem()->data(Qt::UserRole+1).toString())
                    && !QApplication::activeModalWidget(),"selected asset displays inline");
                window.grab().save(QDir(outputDirectory).filePath("Nocturne-style-assets.png"));
                view->findChild<QPushButton*>("returnToNotesButton")->click();
                check(!view->isVisible() && editor->isVisible() && editor->toHtml()==originalHtml
                    && editor->textCursor().position()==originalPosition,"return preserves original note and reading position");
                window.findChild<QAction*>("styleLibraryAction")->trigger();
                check(window.findChildren<QWidget*>("styleLibraryWorkspace").size()==1 && view->isVisible(),
                    "all entry points reuse one workspace");
                auto* description=view->findChild<QPlainTextEdit*>("styleProjectDescription");
                const auto savedDescription=styles.project(library,id)->description;
                description->setPlainText(QStringLiteral("尚未保存的说明"));
                auto answer=[&](QMessageBox::StandardButton choice) {
                    modal("nocturneMessageDialog",[&]{view->findChild<QPushButton*>("returnToNotesButton")->click();},
                        [choice](QDialog* dialog){
                            dialog->findChild<QPushButton*>(QString("messageButton_%1").arg(int(choice)))->click();
                        });
                };
                answer(QMessageBox::Cancel);
                check(view->isVisible() && description->toPlainText()==QStringLiteral("尚未保存的说明")
                    && styles.project(library,id)->description==savedDescription,"cancel keeps project draft and workspace open");
                answer(QMessageBox::No);
                check(!view->isVisible() && styles.project(library,id)->description==savedDescription,
                    "discard leaves stored project unchanged");
                window.findChild<QAction*>("styleLibraryAction")->trigger();
                description->setPlainText(QStringLiteral("已确认的项目说明"));
                answer(QMessageBox::Yes);
                check(!view->isVisible() && styles.project(library,id)->description==QStringLiteral("已确认的项目说明"),
                    "save on leave persists project description");
            }
        }
    }
    std::cout << (ok ? "PASS" : "FAIL")
              << ": source conflicts, recovery, templates, find, capture, MCP, voice insertion\n";
    return ok;
}

#include "MainWindow.h"
#include "WorkspaceStore.h"
#include "DocumentImporter.h"
#include "DocumentOutline.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "FolderComboBox.h"
#include "FindBar.h"
#include "TextDiff.h"
#include "DiffView.h"
#include "PdfReader.h"
#include "PdfDocument.h"
#include "MathSupport.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "StickyNoteWindow.h"
#include "AiExchange.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <algorithm>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
QString refreshSummary(const QList<DocumentChange>& changes,int errors)
{
    int added=0,updated=0,folders=0,missing=0;
    for(const auto& change:changes)switch(change.kind){
    case DocumentChangeKind::Added:++added;break;
    case DocumentChangeKind::Updated:++updated;break;
    case DocumentChangeKind::FolderAdded:++folders;break;
    case DocumentChangeKind::Missing:++missing;break;
    }
    return QStringLiteral("新增文档 %1 · 更新文档 %2 · 新增目录 %3 · 来源缺失 %4 · 失败 %5")
        .arg(added).arg(updated).arg(folders).arg(missing).arg(errors);
}
QString changeName(DocumentChangeKind kind)
{
    switch(kind){
    case DocumentChangeKind::Added:return QStringLiteral("新增文档");
    case DocumentChangeKind::Updated:return QStringLiteral("更新文档");
    case DocumentChangeKind::FolderAdded:return QStringLiteral("新增目录");
    case DocumentChangeKind::Missing:return QStringLiteral("来源缺失");
    }
    return {};
}
}

void MainWindow::buildWorkspaceUi()
{
    m_writingLayout->removeWidget(m_editor);
    m_bodyStack = new QStackedWidget(m_writingColumn);
    m_bodyStack->setObjectName("bodyStack");
    m_bodyStack->addWidget(m_editor);
    m_sourceEditor = new QPlainTextEdit(m_bodyStack);
    m_sourceEditor->setObjectName("sourceEditor");
    m_sourceEditor->setFont(QFont(QStringLiteral("Consolas"), 12));
    m_sourceEditor->setFrameShape(QFrame::NoFrame);
    m_sourceEditor->setPlaceholderText(QStringLiteral("直接编辑原文件；保留 Markdown、编码与换行。"));
    m_bodyStack->addWidget(m_sourceEditor);
    m_pdfReader=new PdfReader(m_bodyStack);m_bodyStack->addWidget(m_pdfReader);
    m_sourceBar = new QFrame(m_writingColumn);
    m_sourceBar->setObjectName("sourceBar");
    auto* sourceRow = new QHBoxLayout(m_sourceBar);
    sourceRow->setContentsMargins(0, 0, 0, 5);
    m_sourceState = new QLabel(m_sourceBar);
    m_sourceState->setObjectName("sourceState");
    m_sourceState->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    sourceRow->addWidget(m_sourceState, 1);
    auto button = [&](const QString& label, const char* name)
    {
        auto* b = new QToolButton(m_sourceBar);
        b->setText(label);
        b->setObjectName(name);
        sourceRow->addWidget(b);
        return b;
    };
    m_sourceToggle = button(QStringLiteral("预览"), "sourceToggle");
    auto* compare = button(QStringLiteral("比较"), "compareSourceButton");
    auto* reload = button(QStringLiteral("重载"), "reloadSourceButton");
    auto* relink = button(QStringLiteral("关联"), "relinkSourceButton");
    auto* preserve = button(QStringLiteral("保存副本"), "preserveSourceButton");
    m_writingLayout->addWidget(m_sourceBar);
    m_sourceBar->hide();
    m_findBar = new FindBar(m_editor, m_sourceEditor, m_writingColumn);
    m_writingLayout->addWidget(m_findBar);
    m_writingLayout->addWidget(m_bodyStack, 1);
    connect(m_sourceToggle, &QToolButton::clicked, this, &MainWindow::toggleSourceView);
    connect(compare, &QToolButton::clicked, this, &MainWindow::compareSource);
    connect(reload, &QToolButton::clicked, this, &MainWindow::reloadSource);
    connect(relink, &QToolButton::clicked, this, &MainWindow::relinkSource);
    connect(preserve, &QToolButton::clicked, this, &MainWindow::preserveSource);
    connect(m_sourceEditor, &QPlainTextEdit::textChanged, this,
        [this]
        {
            if (m_loadingNote || m_currentNoteId <= 0) return;
            scheduleSave();
            updateWordCount();
        });
    connect(m_outlineButton, &QToolButton::clicked, this,
        [this](bool checked)
        {
            if (checked && m_linkedSource && m_bodyStack->currentIndex() == 1)
                toggleSourceView();
        });
    auto action = [this](const QString& label, const char* name, const QKeySequence& shortcut)
    {
        auto* value = new QAction(label, this);
        value->setObjectName(name);
        value->setShortcut(shortcut);
        addAction(value);
        return value;
    };
    connect(action(QStringLiteral("查找"), "findNoteAction", QKeySequence::Find), &QAction::triggered, this,
        [this] { m_findBar->open(); });
    connect(action(QStringLiteral("替换"), "replaceNoteAction", QKeySequence::Replace), &QAction::triggered,
        this, [this] { m_findBar->open(true); });
    auto* navigationRow = new QHBoxLayout;
    navigationRow->setObjectName("noteViewRow");
    navigationRow->setSpacing(4);
    for (const auto& choice : QList<QPair<QString, QString>> { { QStringLiteral("全部"), "all" },
             { QStringLiteral("最近"), "recent" }, { QStringLiteral("置顶"), "pinned" } })
    {
        auto* view = new QToolButton(m_navigation);
        view->setText(choice.first);
        view->setObjectName("noteView_" + choice.second);
        view->setProperty("noteView", true);
        view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        view->setCheckable(true);
        view->setChecked(choice.second == m_viewMode);
        navigationRow->addWidget(view);
        connect(view, &QToolButton::clicked, this,
            [this, mode = choice.second]
            {
                if (!saveCurrentNote())
                    return;
                m_viewMode = mode;
                for (const auto& name : { "all", "recent", "pinned" })
                    if (auto* item = findChild<QToolButton*>(QString("noteView_") + name))
                        item->setChecked(m_viewMode == name);
                refreshNotes();
            });
    }
    auto* refresh = new QToolButton(m_navigation);
    refresh->setText(QStringLiteral("刷新"));
    refresh->setAccessibleName(QStringLiteral("刷新外部目录"));
    NocturneUi::setGlyph(refresh, NocturneUi::Glyph::Refresh);
    refresh->setObjectName("refreshLinkedFoldersButton");
    refresh->setToolTip(QStringLiteral("刷新所选目录中的外部文档"));
    m_navigation->findChild<QHBoxLayout*>("folderFilterRow")->insertWidget(1, refresh);
    connect(refresh, &QToolButton::clicked, this, &MainWindow::refreshLinkedFolders);
    auto* nav = qobject_cast<QVBoxLayout*>(m_navigation->layout());
    nav->insertLayout(nav->indexOf(m_noteList)-1, navigationRow);
    auto* webLibrary = new QPushButton(QStringLiteral("网页资料库"), m_navigation);
    webLibrary->setObjectName("webLibrarySidebarButton");
    webLibrary->setAccessibleName(QStringLiteral("网页资料库"));
    webLibrary->setToolTip(QStringLiteral("网页、参考图与素材"));
    webLibrary->setMinimumHeight(32);
    NocturneUi::setGlyph(webLibrary, NocturneUi::Glyph::Image);
    connect(webLibrary, &QPushButton::clicked, this, &MainWindow::showStyleLibrary);
    m_navigation->findChild<QHBoxLayout*>("noteExtensions")->addWidget(webLibrary, 1);
    auto* header = findChild<QFrame*>("documentHeader");
    auto* row = qobject_cast<QHBoxLayout*>(header->layout());
    m_backButton = new QToolButton(header);
    NocturneUi::setGlyph(m_backButton, NocturneUi::Glyph::ArrowLeft);
    m_backButton->setToolTip(QStringLiteral("上一篇 · Alt+Left"));
    m_backButton->setShortcut(QKeySequence("Alt+Left"));
    m_backButton->setEnabled(false);
    m_forwardButton = new QToolButton(header);
    NocturneUi::setGlyph(m_forwardButton, NocturneUi::Glyph::ArrowRight);
    m_forwardButton->setToolTip(QStringLiteral("下一篇 · Alt+Right"));
    m_forwardButton->setShortcut(QKeySequence("Alt+Right"));
    m_forwardButton->setEnabled(false);
    row->insertWidget(0, m_forwardButton);
    row->insertWidget(0, m_backButton);
    connect(m_backButton, &QToolButton::clicked, this, [this] { navigateHistory(-1); });
    connect(m_forwardButton, &QToolButton::clicked, this, [this] { navigateHistory(1); });
    m_todoFolderFilter = new FolderComboBox(m_todoPane);
    m_todoFolderFilter->setObjectName("todoFolderFilter");
    m_todoFolderFilter->setToolTip(QStringLiteral("按待办来源项目筛选"));
    auto* todos = qobject_cast<QVBoxLayout*>(m_todoPane->layout());
    todos->insertWidget(todos->indexOf(m_todoList), m_todoFolderFilter);
    connect(m_todoFolderFilter, &QComboBox::currentIndexChanged, this,
        [this]
        {
            if (!m_loadingFolders)
                refreshTodos();
        });
    connect(m_editor, &NoteEditor::captureRequested, this, &MainWindow::captureSelection);
    connect(m_editor, &NoteEditor::convertMathRequested, this, &MainWindow::convertCurrentNoteMath);
    m_sourceEditor->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sourceEditor, &QWidget::customContextMenuRequested, this,
        [this](const QPoint& point)
        {
            auto* menu = m_sourceEditor->createStandardContextMenu();
            menu->addSeparator();
            menu->addAction(m_convertMathAction);
            auto* capture
                = menu->addAction(QStringLiteral("选段生成便签"), this, &MainWindow::captureSelection);
            capture->setEnabled(m_sourceEditor->textCursor().hasSelection());
            NocturneUi::dressMenu(menu); menu->exec(m_sourceEditor->mapToGlobal(point));
            delete menu;
        });
}
void MainWindow::loadSourceState(qint64 noteId, const NoteRecord& note)
{
    m_sourceBar->setVisible(m_linkedSource.has_value());
    const bool pdf=m_linkedSource&&m_linkedSource->sourceKind=="pdf";
    m_sourceToggle->setVisible(!pdf);
    findChild<QToolButton*>("compareSourceButton")->setVisible(!pdf);
    if(pdf){
        m_sourceEditor->clear();m_sourceEditor->setReadOnly(true);m_findBar->hide();
        const bool managed=ManagedStorage(*m_database).containing(m_linkedSource->sourcePath).has_value();
        findChild<QToolButton*>("preserveSourceButton")->setEnabled(!managed);
        m_sourceState->setText(m_sourceLoadError.isEmpty()?QStringLiteral("%1 · %2 · PDF 只读").arg(managed?QStringLiteral("夜航副本"):QStringLiteral("关联原文件"),QFileInfo(m_linkedSource->sourcePath).fileName()):m_sourceLoadError);
        m_sourceState->setToolTip(m_linkedSource->sourcePath);
        m_pdfReader->load(m_linkedSource->sourcePath);m_bodyStack->setCurrentWidget(m_pdfReader);
        WorkspaceStore(*m_database).recordPosition(noteId,0,0,true);
        return;
    }
    if (m_linkedSource)
    {
        m_sourceEditor->setPlainText(m_sourceSnapshot ? m_sourceSnapshot->text : note.plainText);
        m_sourceEditor->setReadOnly(!m_sourceSnapshot || !m_sourceLoadError.isEmpty());
        const bool managed = ManagedStorage(*m_database).containing(m_linkedSource->sourcePath).has_value();
        findChild<QToolButton*>("preserveSourceButton")->setEnabled(!managed);
        m_sourceState->setText(m_sourceLoadError.isEmpty()
                ? QStringLiteral("%1 · %2 · %3")
                      .arg(managed ? QStringLiteral("夜航副本") : QStringLiteral("关联原文件"),
                          QFileInfo(m_linkedSource->sourcePath).fileName(),
                          SourceFile::encodingName(m_sourceSnapshot->encoding))
                : m_sourceLoadError);
        m_sourceState->setToolTip(m_linkedSource->sourcePath);
        m_bodyStack->setCurrentIndex(1);
        m_sourceToggle->setText(QStringLiteral("预览"));
    }
    else
    {
        m_sourceEditor->clear();
        m_bodyStack->setCurrentIndex(0);
    }
    m_findBar->setSourceMode(m_linkedSource.has_value());
    auto store = WorkspaceStore(*m_database);
    const auto state = store.activity(noteId);
    const bool sourceMode = m_linkedSource && (!state.openedAt.isValid() || state.sourceMode);
    m_bodyStack->setCurrentIndex(sourceMode ? 1 : 0);
    m_findBar->setSourceMode(sourceMode);
    m_sourceToggle->setText(sourceMode ? QStringLiteral("预览") : QStringLiteral("源码"));
    QTextDocument* document = sourceMode ? m_sourceEditor->document() : m_editor->document();
    QTextCursor cursor(document);
    cursor.setPosition(std::clamp(state.cursor, 0, document->characterCount() - 1));
    if (sourceMode)
        m_sourceEditor->setTextCursor(cursor);
    else
        m_editor->setTextCursor(cursor);
    const QString search = m_searchEdit->text().trimmed();
    if (!search.isEmpty())
    {
        auto found = document->find(search, 0);
        if (!found.isNull())
        {
            if (sourceMode)
                m_sourceEditor->setTextCursor(found);
            else
                m_editor->setTextCursor(found);
        }
    }
    QTimer::singleShot(0, this,
        [this, noteId, scroll = state.scroll, search]
        {
            if (m_currentNoteId != noteId)
                return;
            if (search.isEmpty())
                (m_bodyStack->currentIndex() == 1 ? m_sourceEditor->verticalScrollBar()
                                                  : m_editor->verticalScrollBar())
                    ->setValue(scroll);
            else if (m_bodyStack->currentIndex() == 1)
                m_sourceEditor->ensureCursorVisible();
            else
                m_editor->ensureCursorVisible();
        });
    store.recordPosition(noteId, state.cursor, state.scroll, true, nullptr, sourceMode);
}
void MainWindow::renderSourcePreview()
{
    if (!m_linkedSource)
        return;
    QString html, plain;
    DocumentImporter::renderDocument(m_sourceEditor->toPlainText(), m_linkedSource->sourceKind,
        QFileInfo(m_linkedSource->sourcePath).absolutePath(), &html, &plain);
    const bool loading = m_loadingNote;
    m_loadingNote = true;
    m_editor->setHtml(html);
    m_editor->setReadOnly(true);
    m_outline->rebuild(true);
    m_loadingNote = loading;
}
void MainWindow::toggleSourceView()
{
    if (!m_linkedSource||m_linkedSource->sourceKind=="pdf")
        return;
    const bool preview = m_bodyStack->currentIndex() == 1;
    if (preview)
        renderSourcePreview();
    m_bodyStack->setCurrentIndex(preview ? 0 : 1);
    m_sourceToggle->setText(preview ? QStringLiteral("源码") : QStringLiteral("预览"));
    m_findBar->setSourceMode(!preview);
    updateWordCount();
}
void MainWindow::convertCurrentNoteMath()
{
    if (m_currentNoteId <= 0 || m_currentNoteKind == "sticky") return;
    resumeHeavyContent();
    if (!saveCurrentNote()) return;
    const bool source = m_linkedSource.has_value();
    const bool previewOnly = source && (m_linkedSource->sourceKind == "html" || m_linkedSource->sourceKind == "htm");
    if (source && !previewOnly && m_sourceEditor->isReadOnly()) {
        setStatusMessage(QStringLiteral("源文件暂不可写，请先处理来源栏中的提示。"), true);
        return;
    }
    if (previewOnly) renderSourcePreview();
    QTextDocument* document = source && !previewOnly ? m_sourceEditor->document() : m_editor->document();
    const bool wasLoading = m_loadingNote;
    if (previewOnly) m_loadingNote = true;
    const auto result = MathSupport::convertAllMath(*document,
        source && !previewOnly ? MathSupport::ConversionTarget::MarkdownSource : MathSupport::ConversionTarget::RichText);
    m_loadingNote = wasLoading;
    if (result.converted && !previewOnly) {
        QString error;
        if (!WorkspaceStore(*m_database).capture(m_currentNoteId, QStringLiteral("全文公式转换前"), &error, true)) {
            document->undo();
            setStatusMessage(QStringLiteral("未能保留转换前版本，已撤销转换：%1").arg(error), true);
            return;
        }
        scheduleSave();
        if (!saveCurrentNote()) return;
    }
    if (source) {
        if (!previewOnly) renderSourcePreview();
        m_bodyStack->setCurrentIndex(0);
        m_sourceToggle->setText(QStringLiteral("源码"));
        m_findBar->setSourceMode(false);
    }
    m_outline->rebuild();
    updateDocumentInfo();
    m_editor->setFocus();
    QString message = QStringLiteral("已转换 %1 处公式 · 已有 %2 处 · 保留源码 %3 处")
        .arg(result.converted).arg(result.alreadyFormatted).arg(result.skipped);
    if (!result.converted && !result.alreadyFormatted && !result.skipped)
        message = QStringLiteral("本文没有可转换的 LaTeX；代码块和普通文本保持原样。" );
    if (previewOnly) message += QStringLiteral(" · HTML 仅转换预览，原文件保留");
    else if (result.converted) message += source ? QStringLiteral(" · 在源码页按 Ctrl+Z 撤销") : QStringLiteral(" · Ctrl+Z 撤销");
    setStatusMessage(message, result.skipped > 0);
    if (!result.errors.isEmpty()) m_saveStateLabel->setToolTip(message + "\n" + result.errors.join("\n"));
}
bool MainWindow::keepRecoveryDraft(const QString& html, const QString& plainText)
{
    if (m_currentNoteId <= 0)
        return false;
    NoteSnapshot draft;
    draft.note.id = m_currentNoteId;
    draft.note.title = m_titleEdit->text();
    draft.note.html = html;
    draft.note.plainText = plainText;
    draft.note.folderId = m_currentFolderId;
    draft.note.kind = m_currentNoteKind;
    if (m_linkedSource)
    {
        draft.sourcePath = m_linkedSource->sourcePath;
        if (m_sourceSnapshot)
            draft.sourceBytes = SourceFile::encode(m_sourceEditor->toPlainText(), *m_sourceSnapshot);
    }
    return WorkspaceStore(*m_database).saveDraft(m_currentNoteId, draft);
}
void MainWindow::compareSource()
{
    if (!m_linkedSource)
        return;
    QString error;
    const auto external = SourceFile::read(m_linkedSource->sourcePath, &error);
    NocturneDialog dialog(this);
    dialog.setObjectName("sourceConflictDialog");
    dialog.setWindowTitle(QStringLiteral("比较源文件与编辑内容 · 夜航"));
    dialog.resize(940, 620);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(22, 18, 22, 18);
    auto* explanation = new QLabel(external
            ? QStringLiteral("红色是磁盘版本中被替换的内容，绿色是当前编辑中的新增内容。可切换“两侧原文”比较；双方内容会保留。")
            : error,
        dialog.body());
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    auto* tabs=new QTabWidget(dialog.body());
    auto* difference=new DiffView(tabs);difference->setObjectName("sourceConflictDiff");
    difference->setPlainText(TextDiff::unified(external?external->text:QString(),m_sourceEditor->toPlainText(),QStringLiteral("磁盘版本"),QStringLiteral("编辑版本")));
    tabs->addTab(difference,QStringLiteral("高亮差异"));
    auto* comparison=new QWidget(tabs);auto* row=new QHBoxLayout(comparison);
    auto* left = new QPlainTextEdit(dialog.body());
    auto* right = new QPlainTextEdit(dialog.body());
    left->setReadOnly(true);
    right->setReadOnly(true);
    left->setPlainText(external ? external->text : QStringLiteral("源文件暂不可读"));
    right->setPlainText(m_sourceEditor->toPlainText());
    row->addWidget(left);
    row->addWidget(right);
    tabs->addTab(comparison,QStringLiteral("两侧原文"));layout->addWidget(tabs,1);
    auto* buttons = new QHBoxLayout;
    auto* copy = new QPushButton(QStringLiteral("把我的内容另存为笔记"), dialog.body());
    copy->setObjectName("sourceKeepCopyButton");
    auto* reload = new QPushButton(QStringLiteral("采用外部版本，保留我的草稿"), dialog.body());
    reload->setObjectName("sourceAdoptExternalButton");
    auto* close = new QPushButton(QStringLiteral("继续编辑"), dialog.body());
    reload->setEnabled(external.has_value());
    buttons->addWidget(copy);
    buttons->addWidget(reload);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(copy, &QPushButton::clicked, &dialog,
        [&]
        {
            QString html, plain;
            DocumentImporter::renderDocument(m_sourceEditor->toPlainText(), m_linkedSource->sourceKind,
                QFileInfo(m_linkedSource->sourcePath).absolutePath(), &html, &plain);
            const auto id = m_database->createNote(
                m_titleEdit->text() + QStringLiteral("（编辑副本）"), html, plain, &error, m_currentFolderId);
            if (!id)
            {
                explanation->setText(error);
                return;
            }
            WorkspaceStore(*m_database).clearDraft(m_currentNoteId);
            m_pendingEdit = Edit::None;
            m_saveTimer->stop();
            dialog.accept();
            openNoteById(id);
        });
    connect(reload, &QPushButton::clicked, &dialog,
        [&]
        {
            QString html, plain;
            DocumentImporter::renderDocument(m_sourceEditor->toPlainText(), m_linkedSource->sourceKind,
                QFileInfo(m_linkedSource->sourcePath).absolutePath(), &html, &plain);
            if (!keepRecoveryDraft(html, plain))
            {
                explanation->setText(QStringLiteral("草稿保留失败，尚未替换编辑内容。"));
                return;
            }
            m_pendingEdit = Edit::None;
            m_saveTimer->stop();
            m_noteCache.remove(m_currentNoteId);
            dialog.accept();
            loadNote(m_currentNoteId);
        });
    dialog.exec();
}
void MainWindow::reloadSource()
{
    if (!m_linkedSource)
        return;
    if (hasPendingEdit())
    {
        compareSource();
        return;
    }
    m_noteCache.remove(m_currentNoteId);
    loadNote(m_currentNoteId);
}
void MainWindow::relinkSource()
{
    if(m_linkedSource&&m_linkedSource->sourceKind=="pdf"){
        if(!saveCurrentNote())return;
        const auto file=NocturneDialogs::getOpenFileName(this,QStringLiteral("重新关联 PDF"),
            QFileInfo(m_linkedSource->sourcePath).absolutePath(),QStringLiteral("PDF (*.pdf)"));
        if(file.isEmpty())return;
        QString error;const auto pdf=PdfDocument::inspect(file,&error);QString html,plain;
        if(pdf){
            PdfDocument::describe(*pdf,&html,&plain);auto source=*m_linkedSource;source.sourcePath=pdf->path;source.sourceHash=pdf->hash;
            if(m_database->relinkReadOnlyFile(source,m_currentContentHash,html,plain,&error)){
                m_noteCache.remove(m_currentNoteId);loadNote(m_currentNoteId);return;}
        }
        setStatusMessage(error,true);return;
    }
    if (!m_linkedSource)
        return;
    if (hasPendingEdit())
    {
        compareSource();
        return;
    }
    const auto files = NocturneDialogs::getOpenFileNames(this, QStringLiteral("重新关联源文件"),
        QFileInfo(m_linkedSource->sourcePath).absolutePath(),
        QStringLiteral("文档 (*.md *.markdown *.txt *.html *.htm)"));
    if (files.isEmpty())
        return;
    QString error;
    auto source = SourceFile::read(files.first(), &error);
    if (!source)
    {
        setStatusMessage(error, true);
        return;
    }
    const QString kind = QFileInfo(source->path).suffix().toLower();
    QString html, plain;
    DocumentImporter::renderDocument(
        source->text, kind, QFileInfo(source->path).absolutePath(), &html, &plain);
    WorkspaceStore store(*m_database);
    if (!store.capture(m_currentNoteId, QStringLiteral("重新关联前"), &error, true)
        || !m_database->updateNote(m_currentNoteId, m_titleEdit->text(), html, plain, &error,
            QStringLiteral("重新关联"), m_currentContentHash, &source->bytes, source->path, kind))
    {
        setStatusMessage(error, true);
        return;
    }
    m_noteCache.remove(m_currentNoteId);
    loadNote(m_currentNoteId);
}
void MainWindow::preserveSource()
{
    if (!m_linkedSource || !saveCurrentNote()) return;
    if (NocturneDialogs::question(this, QStringLiteral("保存文档副本"),
        QStringLiteral("将此文档及其本地图片保存到夜航？原件保留，之后编辑保存的副本。整组文档可在左侧目录右键转存。")) != QMessageBox::Yes) return;
    QString error;
    const auto resources = DocumentImporter::localResources(m_linkedSource->sourcePath, &error);
    if (!error.isEmpty()) { setStatusMessage(error, true); return; }
    const auto stored = ManagedStorage(*m_database).preserve(m_linkedSource->sourcePath,
        ContentKind::Documents, resources, &error);
    if (!stored) { setStatusMessage(error, true); return; }
    if(m_linkedSource->sourceKind=="pdf"){
        const auto pdf=PdfDocument::inspect(stored->path,&error);QString html,plain;
        if(pdf){
            PdfDocument::describe(*pdf,&html,&plain);auto source=*m_linkedSource;source.sourcePath=pdf->path;source.sourceHash=pdf->hash;
            if(m_database->relinkReadOnlyFile(source,m_currentContentHash,html,plain,&error)){
                m_noteCache.remove(m_currentNoteId);loadNote(m_currentNoteId);setStatusMessage(QStringLiteral("PDF 副本已保存到夜航，原件保留。"));return;}
        }
        setStatusMessage(error,true);return;
    }
    QString html, plain; QByteArray bytes;
    if (!DocumentImporter::readDocument(stored->path, &html, &plain, &bytes, &error)
        || !m_database->updateNote(m_currentNoteId, m_titleEdit->text(), html, plain, &error,
            QStringLiteral("保存夜航副本"), m_currentContentHash, &bytes, stored->path, m_linkedSource->sourceKind)) {
        setStatusMessage(error, true); return;
    }
    m_noteCache.remove(m_currentNoteId);
    loadNote(m_currentNoteId);
    setStatusMessage(QStringLiteral("已保存文档及图片到夜航；原件保留。"));
}
void MainWindow::refreshLinkedFolders()
{
    if (m_sourceRefresh)
        return;
    if (!saveCurrentNote())
        return;
    const auto* selected = m_noteList->currentItem();
    const qint64 scope = selected && selected->isFolder() ? selected->data(Qt::UserRole).toLongLong()
                                                          : m_folderFilter->currentData().toLongLong();
    m_noteList->collapseFolders();
    const auto selectedFilter=m_folderFilter->currentData().toLongLong();
    QString scopeError;
    auto roots = WorkspaceStore(*m_database).linkedFolderRoots(scope, &scopeError);
    if (roots.isEmpty())
    {
        setStatusMessage(scopeError.isEmpty() ? QStringLiteral("尚未指定刷新目录；请在具体文档目录右键选择“设置为刷新目录”。") : scopeError, !scopeError.isEmpty());
        return;
    }
    QHash<qint64, qint64> parents;
    for (const auto& folder : m_database->listFolders())
        parents.insert(folder.id, folder.parentId);
    QStringList paths;
    QHash<QString, qint64> rootParents;
    QHash<QString,QString> rootLabels;
    for (const auto& root : roots)
    {
        paths.append(root.second);
        rootParents.insert(root.second, parents.value(root.first));
        rootLabels.insert(root.second,m_noteList->folderPath(root.first));
    }
    auto* worker = new DocumentImporter(paths, 0, this, true);
    worker->setRefreshMode();
    worker->setRootParents(rootParents);
    worker->setRootLabels(rootLabels);
    m_sourceRefresh = worker;
    auto* button = findChild<QToolButton*>("refreshLinkedFoldersButton");
    button->setEnabled(false);
    setStatusMessage(QStringLiteral("正在后台刷新外部目录…"));
    connect(worker, &DocumentImporter::progress, this,
        [this](int imported, int skipped, const QString&)
        {
            setStatusMessage(QStringLiteral("刷新外部目录 · 更新 %1 · 无变化 %2").arg(imported).arg(skipped));
        });
    connect(worker, &QThread::finished, this,
        [this, worker, button, selectedFilter]
        {
            m_sourceRefresh = nullptr;
            button->setEnabled(true);
            m_lastRefreshChanges=worker->changes;
            m_lastRefreshErrors=worker->errors;
            const bool hasReport=!m_lastRefreshChanges.isEmpty()||!m_lastRefreshErrors.isEmpty();
            const QString result=hasReport?refreshSummary(m_lastRefreshChanges,m_lastRefreshErrors.size())
                :QStringLiteral("目录刷新完成 · 没有内容变化");
            const bool failed=!m_lastRefreshErrors.isEmpty()||std::any_of(m_lastRefreshChanges.cbegin(),m_lastRefreshChanges.cend(),
                [](const DocumentChange& change){return change.kind==DocumentChangeKind::Missing;});
            worker->deleteLater();
            if(m_quitting)return;
            findChild<QAction*>("refreshChangesAction")->setEnabled(hasReport);
            refreshFolders(selectedFilter);
            refreshNotes(m_currentNoteId);
            setStatusMessage(result+(hasPendingEdit()?QStringLiteral(" · 当前编辑尚未保存，请先处理保存提示。"):QString()),failed||hasPendingEdit());
            if(hasReport&&isVisible()&&!isMinimized()&&!QApplication::activeModalWidget())showRefreshChanges();
        });
    worker->start(QThread::LowPriority);
}

void MainWindow::showRefreshChanges()
{
    const auto changes=m_lastRefreshChanges;
    const auto errors=m_lastRefreshErrors;
    if(changes.isEmpty()&&errors.isEmpty())return;
    NocturneDialog dialog(this);
    dialog.setObjectName("refreshChangesDialog");
    dialog.setWindowTitle(QStringLiteral("刷新明细 · 夜航"));dialog.resize(940,620);
    auto* layout=new QVBoxLayout(dialog.body());layout->setContentsMargins(24,20,24,20);layout->setSpacing(14);
    const bool changed=std::any_of(changes.cbegin(),changes.cend(),[](const DocumentChange& change){return change.kind!=DocumentChangeKind::Missing;});
    auto* heading=new QLabel(changed?QStringLiteral("刷新发现变更"):QStringLiteral("刷新发现来源问题"));
    heading->setObjectName("dialogHeading");layout->addWidget(heading);
    auto* summary=new QLabel(refreshSummary(changes,errors.size()));summary->setObjectName("refreshChangesSummary");
    summary->setWordWrap(true);layout->addWidget(summary);
    auto* splitter=new QSplitter;
    auto* list=new QListWidget(splitter);list->setObjectName("refreshChangesList");list->setMinimumWidth(260);
    auto* details=new DiffView(splitter);details->setObjectName("refreshChangeDetails");
    splitter->setStretchFactor(1,1);layout->addWidget(splitter,1);
    constexpr int maxItems=500;
    for(int i=0;i<changes.size()&&list->count()<maxItems;++i){
        const auto& change=changes[i];
        auto* item=new QListWidgetItem(changeName(change.kind)+QStringLiteral(" · ")+QFileInfo(change.sourcePath).fileName()
            +'\n'+change.displayPath,list);
        item->setData(Qt::UserRole,i);item->setToolTip(change.displayPath);item->setSizeHint(QSize(0,60));
    }
    for(int i=0;i<errors.size()&&list->count()<maxItems;++i){
        auto* item=new QListWidgetItem(QStringLiteral("读取失败 · ")+errors[i],list);item->setData(Qt::UserRole,-i-1);
    }
    if(changes.size()+errors.size()>maxItems)layout->addWidget(new QLabel(QStringLiteral("明细较多，仅列出前 500 项；文档更新仍全部保存，可在航迹中查看。")));
    auto* row=new QHBoxLayout;auto* open=new QPushButton(QStringLiteral("查看这篇笔记"));open->setObjectName("openRefreshedNoteButton");row->addWidget(open);row->addStretch();
    auto* close=new QPushButton(QStringLiteral("知道了"));close->setObjectName("closeRefreshChangesButton");row->addWidget(close);layout->addLayout(row);
    qint64 selectedNote=0,openNote=0;
    connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(open,&QPushButton::clicked,&dialog,[&]{openNote=selectedNote;dialog.accept();});
    connect(list,&QListWidget::currentRowChanged,&dialog,[&](int index){
        selectedNote=0;QString text;
        if(index>=0){
            const int at=list->item(index)->data(Qt::UserRole).toInt();
            if(at<0)text=QStringLiteral("读取失败\n\n")+errors[-at-1]+QStringLiteral("\n\n已有笔记保留，未用空内容覆盖。");
            else{
                const auto& change=changes[at];selectedNote=change.noteId;
                text=changeName(change.kind)+QStringLiteral("\n路径：")+change.displayPath+"\n\n";
                if(change.kind==DocumentChangeKind::Missing)text+=QStringLiteral("文件不在原路径，可能已移走或暂时不可用。笔记、缓存正文与来源记录均保留，没有自动删除。");
                else if(change.kind==DocumentChangeKind::FolderAdded)text+=QStringLiteral("已将此子目录加入文件树，目录保持收起。");
                else if(const auto source=m_database->linkedSource(change.noteId);source&&source->sourceKind=="pdf")
                    text+=QStringLiteral("PDF 文件已登记或发生变化，可打开阅读。二进制文件不生成正文差异，也不通过编辑器改写。");
                else{
                    WorkspaceStore store(*m_database);
                    auto after=change.afterVersion?store.version(change.afterVersion):store.snapshot(change.noteId);
                    auto before=change.beforeVersion?store.version(change.beforeVersion):std::optional<NoteSnapshot>();
                    if(after&&after->note.id!=change.noteId)after.reset();
                    if(before&&before->note.id!=change.noteId)before.reset();
                    if(!after||(change.kind==DocumentChangeKind::Updated&&!before))
                        text+=QStringLiteral("本轮历史快照已按保留策略清理，可打开笔记查看当前正文和已有航迹。");
                    else{
                        const auto current=AiExchange::markdown(*after);
                        if(change.kind==DocumentChangeKind::Added)text+=QStringLiteral("新增内容：\n")+current.left(64*1024)
                            +(current.size()>64*1024?QStringLiteral("\n\n内容较长，完整正文请打开笔记查看。"):QString());
                        else{
                            const auto previous=AiExchange::markdown(*before);
                            if(previous.size()+current.size()>512*1024)text+=QStringLiteral("正文较长，本轮保存了刷新前后的航迹；请打开笔记，在航迹中查看完整差异。");
                            else{
                                const auto diff=TextDiff::unified(previous,current,QStringLiteral("刷新前"),QStringLiteral("刷新后"));
                                text+=QStringLiteral("具体变更（- 为之前，+ 为之后）：\n")+diff.left(64*1024)
                                    +(diff.size()>64*1024?QStringLiteral("\n差异较长，仅显示前 64 KiB；完整记录保留在航迹中。"):QString());
                            }
                        }
                    }
                }
            }
        }
        details->setPlainText(text);open->setEnabled(selectedNote>0&&m_database->note(selectedNote).has_value());
    });
    list->setCurrentRow(0);dialog.exec();
    if(openNote>0)openNoteById(openNote);
}

void MainWindow::relinkSelectedDirectory()
{
    if (!saveCurrentNote())
        return;
    const qint64 id = selectedFolderFilter();
    const QString target
        = NocturneDialogs::getExistingDirectory(this, QStringLiteral("选择对接目录的新位置"));
    if (target.isEmpty())
        return;
    QString error;
    int count = 0;
    if (!WorkspaceStore(*m_database).relinkFolder(id, target, &error, &count))
    {
        setStatusMessage(error, true);
        return;
    }
    m_noteCache.clear();
    loadNote(m_currentNoteId);
    setStatusMessage(QStringLiteral("目录路径已重新关联 · %1 个文件引用已更新").arg(count));
}
void MainWindow::preserveSelectedDirectory()
{
    if (!saveCurrentNote() || m_sourceRefresh) return;
    if (NocturneDialogs::question(this, QStringLiteral("保存目录副本"),
        QStringLiteral("将此文档目录及素材保存到夜航，并更新本组的文件关联？原目录保留；后续编辑保存的副本，刷新范围也随之更新。")) != QMessageBox::Yes) return;
    QString error;
    int count = 0;
    WorkspaceStore store(*m_database);
    const auto resources = DocumentImporter::localResources(store.linkedFolderPath(selectedFolderFilter()), &error);
    if (!error.isEmpty() || !store.preserveFolder(selectedFolderFilter(), &error, &count, resources)) {
        setStatusMessage(error, true); return;
    }
    m_noteCache.clear();
    loadNote(m_currentNoteId);
    refreshFolders();
    setStatusMessage(QStringLiteral("已保存目录到夜航 · %1 个文档关联已更新 · 原件保留").arg(count));
}

void MainWindow::configureSelectedRefreshRoot()
{
    WorkspaceStore store(*m_database);
    const QString path = store.linkedFolderPath(selectedFolderFilter());
    if (path.isEmpty()) return;
    const bool enabled = store.refreshRootPaths().contains(path, Qt::CaseInsensitive);
    if (!enabled && NocturneDialogs::question(this, QStringLiteral("确认刷新范围"),
            QStringLiteral("今后刷新会读取以下目录及所有子目录中的 MD、TXT、HTML 文档：\n\n%1\n\n"
                           "请选择实际存放文档的目录。整个项目目录可能包含大量生成文件。")
                .arg(QDir::toNativeSeparators(path)), QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes) return;
    QString error;
    if (!store.setRefreshRoot(path, !enabled, &error)) { setStatusMessage(error, true); return; }
    setStatusMessage(enabled ? QStringLiteral("已取消此目录的独立刷新设置，笔记保留。")
                             : QStringLiteral("已保存刷新目录；刷新不会自动扩大到上级目录。"));
}
void MainWindow::rememberReadingPosition()
{
    if (m_currentNoteId <= 0 || m_loadingNote || m_contentSuspended || !m_bodyStack)
        return;
    const bool source = m_bodyStack->currentIndex() == 1;
    WorkspaceStore(*m_database)
        .recordPosition(m_currentNoteId,
            source ? m_sourceEditor->textCursor().position() : m_editor->textCursor().position(),
            source ? m_sourceEditor->verticalScrollBar()->value() : m_editor->verticalScrollBar()->value(),
            false, nullptr, source);
}
void MainWindow::openNoteById(qint64 id)
{
    if (!showNotes()) return;
    if (!m_database->note(id))
    {
        setStatusMessage(QStringLiteral("这篇笔记已被移除，可以到恢复中心查看。"), true);
        return;
    }
    if (!saveCurrentNote())
        return;
    if(m_graphActive)leaveStarMap();
    clearCatalogFilters();
    {
        QSignalBlocker b(m_folderFilter);
        m_folderFilter->setCurrentIndex(0);
    }
    {
        QSignalBlocker b(m_searchEdit);
        m_searchEdit->clear();
    }
    refreshNotes(id,NotebookTree::Refresh::Reveal);
}
void MainWindow::navigateHistory(int delta)
{
    const int index = m_navigationIndex + delta;
    if (index < 0 || index >= m_navigationHistory.size() || !saveCurrentNote())
        return;
    m_historyJump = true;
    m_navigationIndex = index;
    openNoteById(m_navigationHistory[index]);
    m_historyJump = false;
    m_backButton->setEnabled(m_navigationIndex > 0);
    m_forwardButton->setEnabled(m_navigationIndex + 1 < m_navigationHistory.size());
}
void MainWindow::captureSelection()
{
    const bool source = m_bodyStack->currentIndex() == 1;
    const auto selection = source ? m_sourceEditor->textCursor() : m_editor->textCursor();
    const QString text = selection.selectedText().replace(QChar::ParagraphSeparator, '\n');
    if (text.trimmed().isEmpty())
        return;
    if (!saveCurrentNote())
        return;
    QString error;
    const qint64 id = m_database->saveStickyNote(0, text, &error);
    if (id <= 0
        || !WorkspaceStore(*m_database)
            .setCaptureSource(id, m_currentNoteId, selection.selectionStart(), text, &error))
    {
        setStatusMessage(error, true);
        return;
    }
    openSticky(id);
    setStatusMessage(QStringLiteral("已生成便签，原文保留，可从便签返回来源。"));
}

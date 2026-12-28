#include "MainWindow.h"
#include "MemoryLibrary.h"
#include "AiExchange.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "NoteEditor.h"
#include "NotebookTree.h"
#include "FolderComboBox.h"
#include "TextDiff.h"
#include "DiffView.h"
#if NOCTURNE_ENABLE_REVIEW_TARGETS
#include "ReviewTarget.h"
#endif
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

void MainWindow::showMemoryLibrary()
{
    if (!saveCurrentNote())
        return;
    refreshFolders();
    selectCurrentFolderInEditor();
    MemoryLibraryStore store(*m_database);
    NocturneDialog dialog(this);
    dialog.setObjectName("memoryLibraryDialog");
    dialog.setWindowTitle(QStringLiteral("AI 资料库 · 夜航"));
#if NOCTURNE_ENABLE_REVIEW_TARGETS
    dialog.resize(qMin(1140,qMax(680,width()-40)),qMin(780,qMax(520,height()-40)));
#else
    dialog.resize(1140,780);
#endif
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(14);
    auto* heading = new QLabel(QStringLiteral("给下一次工作，留一张清楚的航图。"), dialog.body());
    heading->setObjectName("dialogHeading");
    layout->addWidget(heading);
    auto* status = new QLabel(dialog.body());
    status->setObjectName("memoryStatus");
    status->setWordWrap(true);
    auto* top = new QHBoxLayout;
    auto* chooser = new QComboBox(dialog.body());
    chooser->setObjectName("memoryLibraryChooser");
    top->addWidget(chooser, 1);
    auto* create = new QPushButton(QStringLiteral("创建 codex资料库"), dialog.body());
    create->setObjectName("createMemoryLibraryButton");
    top->addWidget(create);
    auto* enabled = new QCheckBox(QStringLiteral("启用组内 MCP 共享"), dialog.body());
    enabled->setObjectName("memoryEnabled");
    top->addWidget(enabled);
    auto* images = new QCheckBox(QStringLiteral("允许直接引用的图片"), dialog.body());
    images->setObjectName("memoryImagesEnabled");
    top->addWidget(images);
    layout->addLayout(top);
    layout->addWidget(status);
    auto* tabs = new QTabWidget(dialog.body());
    layout->addWidget(tabs, 1);
    auto* map = new QWidget(tabs);
    auto* mapLayout = new QVBoxLayout(map);
    map->setObjectName("memoryPage");
    mapLayout->setContentsMargins(16, 16, 16, 16);
    auto* table = new QTreeWidget(map);
    table->setObjectName("memoryProjects");
    table->setRootIsDecorated(false);
    table->setColumnCount(5);
    table->setHeaderLabels({ QStringLiteral("项目"), QStringLiteral("进度说明"), QStringLiteral("下一步"),
        QStringLiteral("资料"), QStringLiteral("确认状态") });
    table->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->setColumnWidth(0, 160);
    table->setColumnWidth(1, 120);
    table->setColumnWidth(3, 60);
    table->setColumnWidth(4, 130);
    mapLayout->addWidget(table, 1);
    auto* form = new QFormLayout;
    auto* projectFolder = new FolderComboBox(map);
    projectFolder->setObjectName("memoryProjectFolder");
    form->addRow(QStringLiteral("项目目录"), projectFolder);
    auto* stage = new QLineEdit(map);
    stage->setObjectName("memoryProjectStage");
    stage->setMaxLength(80);
    stage->setPlaceholderText(QStringLiteral("例如：界面已联调，等待实际使用验收"));
    form->addRow(QStringLiteral("进度说明"), stage);
    auto* next = new QLineEdit(map);
    next->setObjectName("memoryProjectNext");
    next->setMaxLength(2000);
    form->addRow(QStringLiteral("下一步"), next);
    auto* blocker = new QLineEdit(map);
    blocker->setMaxLength(2000);
    blocker->setObjectName("memoryProjectBlocker");
    blocker->setPlaceholderText(QStringLiteral("没有阻塞可留空"));
    form->addRow(QStringLiteral("阻塞"), blocker);
    auto* evidence = new QComboBox(map);
    evidence->setObjectName("memoryProjectEvidence");
    form->addRow(QStringLiteral("依据文档"), evidence);
    mapLayout->addLayout(form);
    auto* projectRow = new QHBoxLayout;
    auto* saveProject = new QPushButton(QStringLiteral("保存并确认进度"), map);
    saveProject->setObjectName("confirmMemoryProjectButton");
    saveProject->setProperty("primaryAction", true);
    projectRow->addWidget(saveProject);
    auto* openEvidence = new QPushButton(QStringLiteral("阅读依据"), map);
    projectRow->addWidget(openEvidence);
    projectRow->addStretch();
    auto* copyOverview = new QPushButton(QStringLiteral("复制项目总览"), map);
    projectRow->addWidget(copyOverview);
    mapLayout->addLayout(projectRow);
    tabs->addTab(map, QStringLiteral("项目航图"));
    auto* scope = new QWidget(tabs);
    auto* scopeLayout = new QVBoxLayout(scope);
    scope->setObjectName("memoryPage");
    scopeLayout->setContentsMargins(16, 16, 16, 16);
    auto* scopeHint = new QLabel(
        QStringLiteral("只有本组及下级文档可读。新文档随组加入；移出后立即失效。组外链接不会扩大权限。"),
        scope);
    scopeHint->setWordWrap(true);
    scopeLayout->addWidget(scopeHint);
    auto* guide = new QComboBox(scope);
    guide->setObjectName("memoryGuideChooser");
    scopeLayout->addWidget(new QLabel(QStringLiteral("入口指引"), scope));
    scopeLayout->addWidget(guide);
    auto* split = new QSplitter(scope);
    auto* documents = new QListWidget(split);
    documents->setObjectName("memoryDocuments");
    auto* preview = new QPlainTextEdit(split);
    preview->setObjectName("memoryGuidePreview");
    preview->setReadOnly(true);
    split->setStretchFactor(1, 1);
    scopeLayout->addWidget(split, 1);
    auto* guideRow = new QHBoxLayout;
    auto* setGuide = new QPushButton(QStringLiteral("设为入口指引"), scope);
    auto* openGuide = new QPushButton(QStringLiteral("打开选中文档"), scope);
    guideRow->addWidget(setGuide);
    guideRow->addWidget(openGuide);
    guideRow->addStretch();
    scopeLayout->addLayout(guideRow);
    tabs->addTab(scope, QStringLiteral("指引与共享范围"));
    auto* inbox = new QWidget(tabs);
    auto* inboxLayout = new QVBoxLayout(inbox);
    inbox->setObjectName("memoryPage");
    inboxLayout->setContentsMargins(16, 16, 16, 16);
    auto* proposals = new QListWidget(inbox);
    proposals->setObjectName("memoryProposals");
    proposals->setMaximumHeight(170);
    inboxLayout->addWidget(proposals);
#if NOCTURNE_ENABLE_REVIEW_TARGETS
    auto* target=new ReviewTarget("memory",inbox);inboxLayout->addWidget(target);
#endif
    auto* diff = new DiffView(inbox);
    diff->setObjectName("memoryProposalDiff");
    diff->setReadOnly(true);
    inboxLayout->addWidget(diff, 1);
    auto* reviewRow = new QHBoxLayout;
    auto* refresh = new QPushButton(QStringLiteral("刷新"), inbox);
    auto* apply = new QPushButton(QStringLiteral("确认并应用"), inbox);
    apply->setObjectName("applyMemoryProposalButton");
    apply->setProperty("primaryAction", true);
    auto* reject = new QPushButton(QStringLiteral("拒绝建议"), inbox);
    reject->setObjectName("rejectMemoryProposalButton");
    reviewRow->addWidget(refresh);
    reviewRow->addWidget(apply);
    reviewRow->addWidget(reject);
    reviewRow->addStretch();
    inboxLayout->addLayout(reviewRow);
    tabs->addTab(inbox, QStringLiteral("待审阅"));
    auto* footer = new QHBoxLayout;
    auto* config = new QPushButton(QStringLiteral("复制 Codex 配置"), dialog.body());
    config->setObjectName("copyMemoryCodexConfigButton");
    footer->addWidget(config);
    auto* jsonConfig = new QPushButton(QStringLiteral("复制通用 MCP 配置"), dialog.body());
    footer->addWidget(jsonConfig);
    footer->addStretch();
    auto* close = new QPushButton(QStringLiteral("完成"), dialog.body());
    footer->addWidget(close);
    layout->addLayout(footer);
    QJsonObject selected;
    QString libraryId;
    auto populateEvidence = [&]
    {
        QSignalBlocker blocker(evidence);
        evidence->clear();
        evidence->addItem(QStringLiteral("未指定（显示待确认）"), qint64(0));
        const qint64 root = projectFolder->currentData().toLongLong();
        if (root > 0)
            for (const auto& note : m_database->listNoteSummaries({}, nullptr, root))
                if (store.contains(libraryId, note.id))
                    evidence->addItem(note.title, note.id);
    };
    auto refreshProposals = [&]
    {
        proposals->clear();
        selected = {};
        diff->clear();
#if NOCTURNE_ENABLE_REVIEW_TARGETS
        target->setEntry(*m_database,{});
#endif
        apply->setEnabled(false);
        reject->setEnabled(false);
        for (const auto& value : store.proposals(libraryId))
        {
            auto p = value.toObject();
            auto* item = new QListWidgetItem(
                (p.value("type").toString() == "project" ? QStringLiteral("项目进度 · ")
                                                         : QStringLiteral("正文更新 · "))
                    + (p.value("title").toString().isEmpty() ? p.value("folder_id").toString()
                                                             : p.value("title").toString()),
                proposals);
            item->setData(Qt::UserRole, p.value("proposalId"));
        }
    };
    auto populate = [&]
    {
        libraryId = chooser->currentData().toString();
        auto value = store.library(libraryId);
        table->clear();
        documents->clear();
        guide->clear();
        preview->clear();
        selected = {};
        {
            QSignalBlocker a(enabled), b(images);
            enabled->setChecked(value && value->enabled);
            images->setChecked(value && value->imagesEnabled);
        }
        enabled->setEnabled(value.has_value());
        images->setEnabled(value.has_value());
        config->setEnabled(value && value->enabled);
        jsonConfig->setEnabled(value && value->enabled);
        QList<FolderRecord> scopedFolders;
        for (const auto& f : m_database->listFolders())
            if (store.registrationSection(libraryId, f.id) == MemorySection::Projects)
                scopedFolders.append(f);
        projectFolder->setFolders(scopedFolders, false);
        populateEvidence();
        for (const auto& p : store.projects(libraryId))
        {
            auto* item = new QTreeWidgetItem(table,
                { p.name, p.stage, p.nextAction, QString::number(p.noteCount),
                    p.stale ? QStringLiteral("待更新") : QStringLiteral("已确认") });
            item->setData(0, Qt::UserRole, p.folderId);
            item->setToolTip(4,
                QStringLiteral("最近确认：%1\n依据文档：%2")
                    .arg(p.verifiedAt, QString::number(p.evidenceId)));
            item->setForeground(4, p.stale ? NocturneUi::sceneColor(NocturneUi::theme().paper.lightness() > 128 ? QColor("#8A5200") : QColor("#E5B076")) : NocturneUi::theme().success);
        }
        for (const auto& note : store.notes(libraryId))
        {
            guide->addItem(note.title, note.id);
            auto* item = new QListWidgetItem(note.title, documents);
            item->setData(Qt::UserRole, note.id);
        }
        if (value)
            guide->setCurrentIndex(guide->findData(value->guideId));
        status->setText(value
                ? QStringLiteral("%1 · %2 篇资料 · %3 个项目 · "
                                 "%4\n共享的是本组最新保存内容，项目状态来自用户确认；依据变化后提示待更新。")
                      .arg(value->name)
                      .arg(documents->count())
                      .arg(table->topLevelItemCount())
                      .arg(value->enabled ? QStringLiteral("共享中") : QStringLiteral("未共享"))
                : QStringLiteral("创建资料库，或在目录右键将已有文档组设为 AI 记忆组。"));
        refreshProposals();
        if (table->topLevelItemCount())
            table->setCurrentItem(table->topLevelItem(0));
    };
    auto populateLibraries = [&](const QString& preferred)
    {
        QSignalBlocker b(chooser);
        chooser->clear();
        for (const auto& value : store.libraries())
            chooser->addItem(value.name, value.id);
        if (!preferred.isEmpty())
            chooser->setCurrentIndex(chooser->findData(preferred));
        if (chooser->currentIndex() < 0 && chooser->count())
            chooser->setCurrentIndex(0);
        populate();
    };
    connect(create, &QPushButton::clicked, &dialog,
        [&]
        {
            QString error;
            auto value = store.ensureCodexLibrary(&error);
            if (!value)
            {
                status->setText(error);
                return;
            }
            refreshFolders();
            refreshNotes(m_currentNoteId);
            populateLibraries(value->id);
        });
    connect(chooser, &QComboBox::currentIndexChanged, &dialog, [&] { populate(); });
    connect(enabled, &QCheckBox::toggled, &dialog,
        [&](bool active)
        {
            QString error;
            if (!store.setEnabled(libraryId, active, &error))
            {
                populate();
                status->setText(error);
            }
            else
                populate();
            m_noteList->setMemoryLibraries(store.libraries());
        });
    connect(images, &QCheckBox::toggled, &dialog,
        [&](bool active)
        {
            QString error;
            if (!store.setImagesEnabled(libraryId, active, &error))
            {
                populate();
                status->setText(error);
            }
            else
                populate();
        });
    connect(projectFolder, &QComboBox::currentIndexChanged, &dialog, [&] { populateEvidence(); });
    connect(table, &QTreeWidget::currentItemChanged, &dialog,
        [&](QTreeWidgetItem* item, QTreeWidgetItem*)
        {
            if (!item)
                return;
            for (const auto& p : store.projects(libraryId))
                if (p.folderId == item->data(0, Qt::UserRole).toLongLong())
                {
                    projectFolder->setCurrentIndex(projectFolder->findData(p.folderId));
                    stage->setText(p.stage);
                    next->setText(p.nextAction);
                    blocker->setText(p.blocker);
                    evidence->setCurrentIndex(evidence->findData(p.evidenceId));
                }
        });
    connect(saveProject, &QPushButton::clicked, &dialog,
        [&]
        {
            MemoryProject p;
            p.folderId = projectFolder->currentData().toLongLong();
            p.stage = stage->text();
            p.nextAction = next->text();
            p.blocker = blocker->text();
            p.evidenceId = evidence->currentData().toLongLong();
            QString error;
            if (!store.saveProject(libraryId, p, &error))
                status->setText(error);
            else
                populate();
        });
    auto open = [&](qint64 id)
    {
        if (id <= 0)
            return;
        dialog.accept();
        openNoteById(id);
    };
    connect(
        openEvidence, &QPushButton::clicked, &dialog, [&] { open(evidence->currentData().toLongLong()); });
    connect(openGuide, &QPushButton::clicked, &dialog,
        [&]
        {
            if (auto* item = documents->currentItem())
                open(item->data(Qt::UserRole).toLongLong());
        });
    connect(documents, &QListWidget::currentItemChanged, &dialog,
        [&](QListWidgetItem* item, QListWidgetItem*)
        {
            if (!item)
                return;
            auto note = m_database->note(item->data(Qt::UserRole).toLongLong());
            if (note)
                preview->setPlainText(note->plainText);
        });
    connect(setGuide, &QPushButton::clicked, &dialog,
        [&]
        {
            QString error;
            if (!store.setGuide(libraryId, guide->currentData().toLongLong(), &error))
                status->setText(error);
            else
                populate();
        });
    connect(copyOverview, &QPushButton::clicked, &dialog,
        [&]
        {
            QApplication::clipboard()->setText(store.overview(libraryId));
            status->setText(QStringLiteral("已复制由项目记录生成的总览。"));
        });
    auto quote = [](const QString& text)
    {
        auto bytes = QJsonDocument(QJsonArray { text }).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(bytes.mid(1, bytes.size() - 2));
    };
    connect(config, &QPushButton::clicked, &dialog,
        [&]
        {
            QApplication::clipboard()->setText(
                QStringLiteral("[mcp_servers.nocturne_memory]\ncommand = %1\nargs = [\"--mcp\", "
                               "\"--library\", %2]\nstartup_timeout_sec = 10\ntool_timeout_sec = 60\n")
                    .arg(quote(AiExchange::mcpExecutable()), quote(libraryId)));
            status->setText(QStringLiteral("已复制持续资料库配置；客户端加载后先读取入口指引。"));
        });
    connect(jsonConfig, &QPushButton::clicked, &dialog,
        [&]
        {
            QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(
                QJsonObject { { "mcpServers",
                    QJsonObject { { "nocturne_memory",
                        QJsonObject { { "command", AiExchange::mcpExecutable() },
                            { "args", QJsonArray { "--mcp", "--library", libraryId } } } } } } })
                    .toJson(QJsonDocument::Indented)));
        });
    connect(refresh, &QPushButton::clicked, &dialog, refreshProposals);
    connect(proposals, &QListWidget::currentItemChanged, &dialog,
        [&](QListWidgetItem* item, QListWidgetItem*)
        {
            selected = {};
            if (!item)
                return;
            selected = store.proposal(item->data(Qt::UserRole).toString());
#if NOCTURNE_ENABLE_REVIEW_TARGETS
            target->setEntry(*m_database,selected);apply->setText(target->confirmationText());
#endif
            QString error;
            bool valid = MemoryLibraryMcp::validateProposal(*m_database, selected, &error);
            apply->setEnabled(valid);
            reject->setEnabled(!selected.isEmpty());
            if (!valid)
            {
                diff->setPlainText(error);
                return;
            }
            if (selected.value("type") == "project")
                diff->setPlainText(store.overview(libraryId)
                    + QStringLiteral("\n\n建议更新项目阶段：%1\n下一步：%2\n阻塞：%3\n依据笔记：%"
                                     "4\n\n应用后标记为用户确认，后续文档变化会再次提示待更新。")
                        .arg(selected.value("stage").toString(), selected.value("next_action").toString(),
                            selected.value("blocker").toString(), selected.value("evidence_id").toString()));
            else
                diff->setPlainText(TextDiff::unified(
                    selected.value("before").toString(), selected.value("markdown").toString()));
        });
    connect(reject, &QPushButton::clicked, &dialog,
        [&]
        {
            QString error;
            if (!store.finishProposal(selected.value("proposalId").toString(), "rejected", &error))
                status->setText(error);
            else
                refreshProposals();
        });
    connect(apply, &QPushButton::clicked, &dialog,
        [&]
        {
            QString error;
            selected = store.proposal(selected.value("proposalId").toString());
            if (!MemoryLibraryMcp::validateProposal(*m_database, selected, &error))
            {
                status->setText(error);
                return;
            }
            bool success = false;
            if (selected.value("type") == "project")
            {
                MemoryProject p;
                p.folderId = selected.value("folder_id").toString().toLongLong();
                p.stage = selected.value("stage").toString();
                p.nextAction = selected.value("next_action").toString();
                p.blocker = selected.value("blocker").toString();
                p.evidenceId = selected.value("evidence_id").toString().toLongLong();
                success = store.saveProject(libraryId, p, &error);
            }
            else
                success = applyReviewedMarkdown(selected, selected.value("markdown").toString(), &error);
            if (!success)
            {
                status->setText(error);
                return;
            }
            if (!store.finishProposal(selected.value("proposalId").toString(), "applied", &error))
            {
                status->setText(error);
                return;
            }
            populate();
            status->setText(QStringLiteral("已应用用户确认的更新；正文原版本保留在航迹。"));
        });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    populateLibraries(QSettings().value("ai/lastMemoryLibrary").toString());
    dialog.exec();
}

#include "MainWindow.h"
#include "DataLocation.h"
#include "DataMigration.h"
#include "NocturneDialogs.h"
#include "StyleLibraryView.h"
#include "StickyNoteWindow.h"
#include "StorageSpace.h"
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <atomic>
#include <memory>

namespace {
QString dataSize(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

enum class SpaceAction { Inspect, Compress, Compact };
struct SpaceJob {
    StorageSpace::Report report;
    StorageSpace::Compression compression;
    std::atomic<qint64> processed{0};
    QString error;
};
}

void MainWindow::showStorageSpace()
{
    if (m_spaceThread) {
        setStatusMessage(QStringLiteral("正在结束上次空间整理，请稍后重试。"));
        return;
    }
    NocturneDialog dialog(this);
    dialog.setObjectName("storageSpaceDialog");
    dialog.setWindowTitle(QStringLiteral("存储空间 · 夜航"));
    dialog.resize(640, 542);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(32, 22, 32, 26);
    layout->setSpacing(14);
    auto* total = new QLabel(QStringLiteral("正在统计本机资料…"));
    total->setObjectName("dialogHeading");
    layout->addWidget(total);
    const auto directory = m_database->dataDirectory();
    auto* location = new QLabel(QDir::toNativeSeparators(directory));
    location->setTextFormat(Qt::PlainText);
    location->setObjectName("storageLocation");
    location->setTextInteractionFlags(Qt::TextSelectableByMouse);
    location->setWordWrap(true);
    layout->addWidget(location);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(20);
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(1, 1);
    struct Row {
        const char* label;
        StorageSpace::Usage StorageSpace::Report::* field;
        QProgressBar* bar = nullptr;
        QLabel* value = nullptr;
    };
    std::array<Row, 5> rows{{
        {"笔记与索引", &StorageSpace::Report::database},
        {"图片附件", &StorageSpace::Report::attachments},
        {"文档与网页副本", &StorageSpace::Report::library},
        {"本地备份", &StorageSpace::Report::backups},
        {"其他文件", &StorageSpace::Report::other},
    }};
    for (int i = 0; i < int(rows.size()); ++i) {
        auto& row = rows[i];
        grid->addWidget(new QLabel(QString::fromUtf8(row.label)), i, 0);
        row.bar = new QProgressBar;
        row.bar->setRange(0, 1000);
        row.bar->setValue(0);
        row.bar->setTextVisible(false);
        row.bar->setFixedHeight(6);
        grid->addWidget(row.bar, i, 1);
        row.value = new QLabel(QStringLiteral("—"));
        grid->addWidget(row.value, i, 2, Qt::AlignRight);
    }
    layout->addLayout(grid);
    auto* databaseInfo = new QLabel;
    databaseInfo->setObjectName("databaseUsage");
    databaseInfo->setWordWrap(true);
    layout->addWidget(databaseInfo);
    auto* details = new QLabel;
    details->setObjectName("backupUsage");
    details->setWordWrap(true);
    layout->addWidget(details);
    auto* note = new QLabel(QStringLiteral(
        "备份压缩后仍可单独打开。整理数据库会重建全文索引并回收空页，保留回收站、航迹和附件。外部关联原件不计入本目录。"));
    note->setObjectName("spaceHint");
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* images = new QCheckBox(QStringLiteral("同时压缩笔记中的 PNG 附件（保留原始字节和路径）"));
    images->setObjectName("includeNoteImages");
    images->hide();
    layout->addWidget(images);
    layout->addStretch();
    auto* status = new QLabel;
    status->setObjectName("storageOperationStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* controls = new QHBoxLayout;
    auto* compress = new QPushButton(QStringLiteral("压缩备份"));
    compress->setObjectName("compressBackups");
    compress->setProperty("primaryAction", true);
    auto* compact = new QPushButton(QStringLiteral("整理数据库"));
    compact->setObjectName("compactDatabase");
    auto* open = new QPushButton(QStringLiteral("打开备份目录"));
    auto* close = new QPushButton(QStringLiteral("关闭"));
    close->setObjectName("closeStorageSpace");
    controls->addWidget(compress);
    controls->addWidget(compact);
    controls->addWidget(open);
    controls->addStretch();
    controls->addWidget(close);
    layout->addLayout(controls);
    connect(open, &QPushButton::clicked, this, &MainWindow::openBackupDirectory);

    StorageSpace::Report report;
    auto updateCompression = [&] {
        const qint64 eligible = report.backups.eligible + (images->isChecked() ? report.attachments.eligible : 0);
        compress->setText(images->isChecked() ? QStringLiteral("无损压缩") : QStringLiteral("压缩备份"));
        compress->setEnabled(!m_spaceThread && report.canCompress && eligible > 0);
        if (!report.canCompress)
            status->setText(QStringLiteral("当前磁盘不支持透明文件压缩，备份仍使用标准文件。"));
        else if (!eligible && !images->isChecked() && report.attachments.eligible > 0)
            status->setText(QStringLiteral("备份无需压缩。还有 %1 的 PNG 附件可选。").arg(dataSize(report.attachments.eligible)));
        else if (!eligible)
            status->setText(QStringLiteral("当前范围内没有需要压缩的大文件。"));
        else
            status->setText(QStringLiteral("可尝试压缩 %1 的文件，节省量取决于内容。").arg(dataSize(eligible)));
    };
    connect(images, &QCheckBox::toggled, &dialog, updateCompression);
    auto run = [&](SpaceAction action) {
        if (m_spaceThread) return;
        if (action != SpaceAction::Inspect) {
            if (m_backupThread || m_sourceRefresh) {
                status->setText(QStringLiteral("正在备份或刷新，请稍后重试。"));
                return;
            }
            QString reason;
            if (action == SpaceAction::Compact && !saveForShutdown(&reason)) {
                status->setText(reason);
                return;
            }
        }
        images->setEnabled(false);
        compress->setEnabled(false);
        compact->setEnabled(false);
        open->setEnabled(false);
        const bool compressing = action == SpaceAction::Compress;
        close->setText(compressing ? QStringLiteral("停止") : QStringLiteral("关闭"));
        status->setText(compressing ? QStringLiteral("正在无损压缩，可在文件之间停止…")
            : action == SpaceAction::Compact ? QStringLiteral("正在检查数据库、整理索引并回收空闲空间…")
                                             : QStringLiteral("正在统计各目录占用…"));
        auto job = std::make_shared<SpaceJob>();
        const auto scope = images->isChecked() ? StorageSpace::Scope::BackupsAndImages : StorageSpace::Scope::Backups;
        QTimer* feedback = nullptr;
        if (compressing) {
            // Keep progress updates bounded even for thousands of files.
            const auto bytes = report.backups.eligible + (images->isChecked() ? report.attachments.eligible : 0);
            feedback = new QTimer(&dialog);
            connect(feedback, &QTimer::timeout, &dialog, [status, job, bytes] {
                status->setText(QStringLiteral("正在压缩 · 已处理 %1 / %2，可在文件之间停止。")
                    .arg(dataSize(job->processed.load()), dataSize(bytes)));
            });
            feedback->start(300);
        }
        auto* worker = QThread::create([job, directory, action, scope] {
            if (action == SpaceAction::Compress)
                job->compression = StorageSpace::compressFiles(directory, scope, [job](qint64 bytes) {
                    job->processed.fetch_add(bytes);
                });
            if (action == SpaceAction::Compact)
                Database::compactStorage(directory, &job->error);
            if (!QThread::currentThread()->isInterruptionRequested())
                job->report = StorageSpace::inspect(directory);
        });
        m_spaceThread = worker;
        connect(worker, &QThread::finished, this, [this, worker] {
            m_spaceThread = nullptr;
            worker->deleteLater();
        });
        connect(worker, &QThread::finished, &dialog, [&, job, action, feedback] {
            if (feedback) {
                feedback->stop();
                feedback->deleteLater();
            }
            if (job->compression.cancelled) {
                dialog.reject();
                return;
            }
            const auto previous = report.database.disk;
            report = job->report;
            const auto all = report.total();
            total->setText(QStringLiteral("夜航资料约占 %1").arg(dataSize(all.disk)));
            for (auto& row : rows) {
                const auto usage = report.*(row.field);
                row.bar->setValue(all.disk ? qRound(1000.0 * usage.disk / all.disk) : 0);
                row.value->setText(dataSize(usage.disk));
                row.value->setToolTip(QStringLiteral("%1 个文件，原始大小 %2").arg(usage.files).arg(dataSize(usage.logical)));
            }
            if (report.activeNotes >= 0) {
                databaseInfo->setText(QStringLiteral("在用 %1 篇 · 回收站 %2 篇 · 航迹 %3 · 库内空闲页 %4")
                    .arg(report.activeNotes).arg(report.deletedNotes).arg(dataSize(report.historyBytes))
                    .arg(dataSize(report.freePagesBytes)));
                databaseInfo->setToolTip(QStringLiteral("航迹和空闲页已含在“笔记与索引”中。空闲页可由 SQLite 直接复用，整理后可归还磁盘。"));
            } else {
                databaseInfo->setText(QStringLiteral("未能读取数据库明细，文件统计仍可查看。"));
                databaseInfo->setToolTip(report.databaseError);
            }
            details->setText(QStringLiteral("自动备份 %1 份 · 手动及更新备份 %2 份 · 压缩已节省约 %3")
                .arg(report.automatic).arg(report.manual).arg(dataSize(all.logical - all.disk)));
            images->setEnabled(true);
            images->setVisible(report.canCompress && report.attachments.eligible > 0);
            if (!report.attachments.eligible) images->setChecked(false);
            updateCompression();
            QString message = status->text();
            if (!job->error.isEmpty()) message = job->error;
            else if (action == SpaceAction::Compact)
                message = QStringLiteral("整理完成，数据库及日志减少约 %1。").arg(dataSize(qMax<qint64>(0, previous - report.database.disk)));
            else if (action == SpaceAction::Compress)
                message = QStringLiteral("已压缩 %1 个文件，节省约 %2。跳过 %3 项。")
                    .arg(job->compression.changed).arg(dataSize(job->compression.saved)).arg(job->compression.skipped);
            if (report.skipped)
                message += QStringLiteral(" 统计时跳过 %1 个链接或不可读项目。").arg(report.skipped);
            status->setText(message);
            compact->setEnabled(report.activeNotes >= 0);
            open->setEnabled(true);
            close->setText(QStringLiteral("关闭"));
        });
        worker->start(QThread::LowPriority);
    };
    connect(compress, &QPushButton::clicked, &dialog, [&] { run(SpaceAction::Compress); });
    connect(compact, &QPushButton::clicked, &dialog, [&] { run(SpaceAction::Compact); });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    run(SpaceAction::Inspect);
    dialog.exec();
    // Do not wait for a large file or SQLite VACUUM on the GUI thread.
    // The window owns the job until it finishes, even if this dialog closes.
    if (m_spaceThread) m_spaceThread->requestInterruption();
}

void MainWindow::showStorageMigrationResult()
{
    const auto job = DataLocation::migration();
    const auto id = job.value("id").toString();
    auto config = DataLocation::settings();
    if (id.isEmpty() || config->value("storage/lastNotifiedMigration").toString() == id) return;
    const auto phase = job.value("phase").toString();
    if (phase != "complete" && phase != "failed") return;
    const auto error = job.value("error").toString();
    setStatusMessage(error.isEmpty() ? QStringLiteral("资料迁移完成 · %1").arg(QDir::toNativeSeparators(m_database->dataDirectory())) : error,
        !error.isEmpty());
    config->setValue("storage/lastNotifiedMigration", id); config->sync();
}

void MainWindow::showStorageSettings()
{
    NocturneDialog dialog(this);
    dialog.setObjectName("storageSettingsDialog");
    dialog.setWindowTitle(QStringLiteral("资料目录 · 夜航"));
    dialog.resize(650, 425);
    auto* layout = new QVBoxLayout(dialog.body());
    layout->setContentsMargins(28, 24, 28, 24); layout->setSpacing(16);
    auto* heading = new QLabel(QStringLiteral("让资料留在你选择的地方"));
    heading->setObjectName("dialogHeading"); layout->addWidget(heading);
    auto* current = new QLabel(QStringLiteral("当前资料目录\n%1").arg(QDir::toNativeSeparators(m_database->dataDirectory())));
    current->setObjectName("currentStorageDirectory"); current->setWordWrap(true);
    current->setTextInteractionFlags(Qt::TextSelectableByMouse); layout->addWidget(current);
    auto* row = new QHBoxLayout;
    auto* target = new QLineEdit(DataLocation::suggested());
    target->setObjectName("storageTargetDirectory"); row->addWidget(target, 1);
    auto* browse = new QPushButton(QStringLiteral("选择文件夹…"));
    browse->setObjectName("chooseStorageDirectory"); row->addWidget(browse); layout->addLayout(row);
    auto* message = new QLabel(QStringLiteral("选择空文件夹或输入新文件夹名称。笔记、图片、网页、语音与历史备份会一起迁移；外部关联目录保留原位。迁移会自动保存并重启夜航，MCP 连接会短暂停顿后自动恢复。核验成功后清理原资料目录。"));
    message->setObjectName("storageMigrationHint"); message->setWordWrap(true); layout->addWidget(message);
    layout->addStretch();
    auto* actions = new QHBoxLayout; actions->addStretch();
    auto* start = new QPushButton(QStringLiteral("一键迁移并重启"));
    start->setObjectName("startStorageMigration"); start->setProperty("primaryAction", true); actions->addWidget(start);
    auto* close = new QPushButton(QStringLiteral("关闭")); actions->addWidget(close); layout->addLayout(actions);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto path = NocturneDialogs::getExistingDirectory(&dialog, QStringLiteral("选择空资料文件夹（可新建）"));
        if (!path.isEmpty()) target->setText(path);
    });
    connect(start, &QPushButton::clicked, &dialog, [&] {
        QString error;
        if (m_backupThread || m_sourceRefresh || m_spaceThread) {
            message->setText(QStringLiteral("正在备份、整理空间或刷新文档，请待当前任务完成后再迁移。")); return;
        }
        if (!DataMigration::validateTarget(m_database->dataDirectory(), target->text().trimmed(), &error)) {
            message->setText(error); return;
        }
        if (m_styleLibrary && !m_styleLibrary->flushPendingEdits()) { message->setText(QStringLiteral("网页项目说明尚未保存，请检查后再迁移。")); return; }
        if (!saveCurrentNote(true)) { message->setText(QStringLiteral("当前笔记未能保存，已保留编辑内容。")); return; }
        for (auto* sticky : m_stickyWindows)
            if (sticky && !sticky->flushSave()) { message->setText(QStringLiteral("有便签未能保存，未开始迁移。")); return; }
        const auto job = DataMigration::prepare(m_database->dataDirectory(), target->text().trimmed(), QCoreApplication::applicationPid(), &error);
        if (job.isEmpty()) { message->setText(error); return; }
        QStringList arguments{"--migrate-data", job};
        const auto test = qApp->property("nocturneLocationSettingsFile").toString();
        if (!test.isEmpty()) arguments.append({"--location-settings", test});
        if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments, QCoreApplication::applicationDirPath())) {
            auto status = DataLocation::migration(); status.insert("phase", "failed"); status.insert("error", QStringLiteral("迁移进程无法启动。")); DataLocation::setMigration(status);
            message->setText(QStringLiteral("迁移进程无法启动，原资料保持不变。")); return;
        }
        dialog.accept();
        requestQuit();
        if (!m_quitting) {
            auto status = DataLocation::migration(); status.insert("phase", "failed"); status.insert("error", QStringLiteral("未能安全退出，迁移已取消。")); DataLocation::setMigration(status);
        }
    });
    dialog.exec();
}

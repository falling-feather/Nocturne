#include "Branding.h"
#include "AiExchange.h"
#include "MemoryLibrary.h"
#include "StyleLibrary.h"
#include "ProfileMigration.h"
#include "DataLocation.h"
#include "DataMigration.h"
#include "BackupManager.h"
#include "Database.h"
#include "GlobalHotkey.h"
#include "MainWindow.h"
#include "DesktopControl.h"
#include "DocumentImporter.h"
#include "NocturneDialogs.h"
#include "NocturneStyle.h"
#include "Appearance.h"

#include <QApplication>
#include <QDir>
#include <QFont>
#include <QLockFile>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QDirIterator>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrl>
#include <QCryptographicHash>
#include <QUuid>
#include <QTextStream>

int main(int argc, char* argv[])
{
    for(int i=1;i<argc;++i){const auto arg=QString::fromLocal8Bit(argv[i]);
        if(arg=="--control")return DesktopControl::runClient(argc,argv);
        if(arg=="--backup-data")return DesktopControl::runClient(argc,argv,true);
    }
    for(int i=1;i<argc;++i)if(QString::fromLocal8Bit(argv[i])==QStringLiteral("--mcp"))return AiExchange::runMcp(argc,argv);
    for(int i=1;i<argc;++i)if(QString::fromLocal8Bit(argv[i])==QStringLiteral("--migrate-data"))return DataMigration::runHelper(argc,argv);
    for(int i=1;i<argc;++i)if(QString::fromLocal8Bit(argv[i])==QStringLiteral("--relocate-data-to"))return DataMigration::runHelper(argc,argv);
    QApplication app(argc, argv);
    if(DesktopControl::updateInProgress()){
        qWarning("Nocturne update is in progress; this launch did not open any window.");return 5;
    }
    const bool backgroundLaunch=app.arguments().contains("--background");
    app.setProperty("backgroundLaunch",backgroundLaunch);
    const bool startupBenchmark = app.arguments().contains(
        QStringLiteral("--benchmark-startup"));
    const bool backgroundBenchmark = app.arguments().contains(
        QStringLiteral("--benchmark-background"));
    const bool benchmarkProfile = startupBenchmark || backgroundBenchmark;
    const bool testProfile = app.arguments().contains(QStringLiteral("--test-profile"));
    const bool linkProjectDocs = app.arguments().contains(QStringLiteral("--link-project-docs"));
    const bool setupLibrary=app.arguments().contains(QStringLiteral("--setup-codex-library"));
    const bool setupStyles=app.arguments().contains(QStringLiteral("--setup-style-library"));
    if ((testProfile || benchmarkProfile)
        && qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") != 1) {
        if (benchmarkProfile) {
            qWarning("Benchmark profiles require NOCTURNE_ALLOW_TEST_PROFILE=1.");
            return 2;
        }
        QApplication::setApplicationDisplayName(NocturneBrand::englishName());
        QApplication::setStyle(QStringLiteral("Fusion"));
        NocturneUi::applyPalette();
        app.setStyleSheet(NocturneUi::styleSheet());
        NocturneDialogs::information(nullptr, QStringLiteral("请使用桌面夜航"),
            QStringLiteral("独立预览入口已停用。请从桌面“夜航 Nocturne”打开统一的笔记库。\n"
                           "隔离配置仅供显式启用的自动化测试使用。"));
        return 2;
    }
    app.setProperty("automationProfile", testProfile || benchmarkProfile);
    const int locationSettings = app.arguments().indexOf("--location-settings");
    if (locationSettings >= 0) {
        if (qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") != 1 || locationSettings + 1 >= app.arguments().size()) return 2;
        app.setProperty("nocturneLocationSettingsFile", app.arguments()[locationSettings + 1]);
    }
    if (testProfile || benchmarkProfile)
        QStandardPaths::setTestModeEnabled(true);
    // 保留旧内部身份，确保 V0.1.1 用户的数据库与 QSettings 原位延续。
    QApplication::setOrganizationName(QStringLiteral("FeatherNote"));
    QApplication::setOrganizationDomain(QStringLiteral("local.feathernote"));
    QApplication::setApplicationName(benchmarkProfile
        ? (backgroundBenchmark ? QStringLiteral("FeatherNoteBackgroundBenchmark")
                               : QStringLiteral("FeatherNoteStartupBenchmark"))
        : (testProfile ? QStringLiteral("FeatherNoteUiSmoke")
                       : QStringLiteral("FeatherNote")));
    QApplication::setApplicationDisplayName(benchmarkProfile
        ? (backgroundBenchmark ? QStringLiteral("Nocturne Background Benchmark")
                               : QStringLiteral("Nocturne Startup Benchmark"))
        : (testProfile ? QStringLiteral("Nocturne UI Smoke")
                       : NocturneBrand::englishName()));
    QApplication::setApplicationVersion(QStringLiteral(NOCTURNE_VERSION));
    QApplication::setWindowIcon(NocturneBrand::appIcon());
    QApplication::setQuitOnLastWindowClosed(false);

    QFont appFont(QStringLiteral("Microsoft YaHei UI"));
    appFont.setPointSize(10);
    QApplication::setFont(appFont);
    QApplication::setStyle(QStringLiteral("Fusion"));
    NocturneUi::setTheme(QSettings().value(QStringLiteral("appearance/theme"), QStringLiteral("night")).toString());
    NocturneUi::setProfile(NocturneUi::readLayout());
    NocturneUi::applyPalette();
    app.setStyleSheet(NocturneUi::styleSheet());

    const QString lockDir = benchmarkProfile || testProfile
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation) : QDir::homePath();
    QDir().mkpath(lockDir);
    QLockFile instanceLock(QDir(lockDir).filePath(benchmarkProfile
        ? (backgroundBenchmark ? QStringLiteral("FeatherNoteBackgroundBenchmark.lock")
                               : QStringLiteral("FeatherNoteStartupBenchmark.lock"))
        : (testProfile ? QStringLiteral("FeatherNoteUiSmoke.lock")
                       : QStringLiteral("FeatherNotePrototype.lock"))));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(100)) {
        if (linkProjectDocs || setupLibrary || setupStyles) {
            qWarning("Night is already running; document linking was not started.");
            return 3;
        }
        QSettings settings;
        QKeySequence configured(
            settings.value(GlobalHotkey::settingsKey(),
                           GlobalHotkey::portableText(GlobalHotkey::defaultSequence()))
                .toString(),
            QKeySequence::PortableText);
        QString validationError;
        if (!GlobalHotkey::validate(configured, &validationError))
            configured = GlobalHotkey::defaultSequence();
        NocturneDialogs::information(nullptr,
                                 QStringLiteral("夜航已在运行"),
                                 QStringLiteral("夜航已经在后台运行。\n"
                                                "请按 %1 新建桌面便签，或从系统托盘打开主窗口。")
                                     .arg(GlobalHotkey::displayText(configured)));
        return 0;
    }

    QString error;
    const auto previousDirectory = DataLocation::configured();
    if ((!testProfile && !benchmarkProfile) || locationSettings >= 0) {
        if (DataLocation::migrationPending()) return 3;
        auto directory = DataLocation::current(&error);
        if (directory.isEmpty() && !DataLocation::configured().isEmpty()) {
            NocturneDialogs::critical(nullptr, QStringLiteral("资料目录不可用"), error);
            directory = NocturneDialogs::getExistingDirectory(nullptr, QStringLiteral("重新定位完整资料目录（包含 notebook.sqlite3）"));
            if (directory.isEmpty()) return 0;
            if (!QFile::exists(QDir(directory).filePath("notebook.sqlite3"))) {
                NocturneDialogs::critical(nullptr, QStringLiteral("未找到原资料"), QStringLiteral("未改变原配置，也未创建空白资料库。")); return 1;
            }
        }
        if (directory.isEmpty()) {
            directory = NocturneDialogs::getExistingDirectory(nullptr, QStringLiteral("选择夜航资料目录（可新建空文件夹）"));
            if (directory.isEmpty()) return 0;
            if (!QDir::isAbsolutePath(directory) || QDir(directory).isRoot() || ManagedStorage::hasPathLink(directory)) {
                NocturneDialogs::critical(nullptr, QStringLiteral("资料目录无效"), QStringLiteral("请选择独立的普通文件夹，不能使用盘符根或链接。")); return 1;
            }
            const auto entries = QDir(directory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            if (!QFile::exists(QDir(directory).filePath("notebook.sqlite3")) && !entries.isEmpty()) {
                NocturneDialogs::critical(nullptr, QStringLiteral("请选择空文件夹"), QStringLiteral("未创建资料库；目标目录已有其他文件。")); return 1;
            }
            if (!QFile::exists(QDir(directory).filePath("notebook.sqlite3"))) {
                const auto legacyAppData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
                if (QFile::exists(QDir(legacyAppData).filePath("notebook.sqlite3"))
                    && !prepareDailyData(legacyAppData, directory, &error)) {
                    NocturneDialogs::critical(nullptr, QStringLiteral("旧资料导入未完成"), error); return 1;
                }
            }
        }
        if (!QDir::isAbsolutePath(directory) || QDir(directory).isRoot() || ManagedStorage::hasPathLink(directory)) {
            NocturneDialogs::critical(nullptr, QStringLiteral("资料目录无效"), QStringLiteral("请选择独立的普通文件夹，不能使用盘符根或链接。")); return 1;
        }
        app.setProperty("nocturneDataDirectory", directory);
    }
    Database database;
    if (!database.open(&error)) {
        if (linkProjectDocs || setupLibrary || setupStyles) {
            qWarning().noquote() << QStringLiteral("无法初始化资料库：") + error;
            return 1;
        }
        NocturneDialogs::critical(nullptr,
                              QStringLiteral("无法打开本地数据"),
                              QStringLiteral("夜航无法初始化本地数据库：\n%1").arg(error));
        return 1;
    }
    if ((!testProfile && !benchmarkProfile) || locationSettings >= 0) {
        if (!DataMigration::repairReferences(database.dataDirectory(), &error)
            || !DataLocation::configure(database.dataDirectory(), &error, previousDirectory)) {
            NocturneDialogs::critical(nullptr, QStringLiteral("资料配置未保存"), error); return 1;
        }
    }

    if(setupStyles){
        StyleLibraryStore store(database);const auto library=store.ensureLibrary(&error);
        const int exampleIndex=app.arguments().indexOf("--style-example-root");
        const auto exampleRoot=exampleIndex>0&&exampleIndex+1<app.arguments().size()?app.arguments()[exampleIndex+1]:QDir(app.applicationDirPath()).filePath("style-examples/moonbay");
        bool created=false;const auto id=store.ensureExample(library,exampleRoot,&error,&created);
        if(library.isEmpty()||id.isEmpty()||(created&&!store.setEnabled(library,true,&error))){qWarning().noquote()<<error;return 1;}
        if(created){auto project=store.project(library,id);project->stage=FrontendStage::Ready;project->description=QStringLiteral("月湾旅记：由生成参考稿复刻的纯前端旅行页面，包含收藏、海岸／山林筛选、目的地明细及响应式布局。两张原创生成图片位于素材页；本机网页交互已验证，不连接后端。");if(!store.updateProject(*project,&error)){qWarning().noquote()<<error;return 1;}}
        QSettings settings;settings.setValue("styles/showOnNextLaunch",true);settings.sync();
        QTextStream(stdout)<<QJsonDocument(QJsonObject{{"libraryId",library},{"projectId",id},{"projects",store.projects(library).size()},{"assets",store.assets(library,id).size()}}).toJson(QJsonDocument::Compact)<<Qt::endl;return settings.status()==QSettings::NoError?0:1;
    }
    if(setupLibrary) {
        MemoryLibraryStore store(database);
        const auto value=store.ensureCodexLibrary(&error);
        if(!value||!store.setEnabled(value->id,true,&error)){qWarning().noquote()<<error;return 1;}
        QSettings settings;settings.setValue("appearance/theme","starsea");settings.setValue("ai/lastMemoryLibrary",value->id);settings.sync();
        QTextStream(stdout)<<QJsonDocument(QJsonObject{{"libraryId",value->id},{"rootId",QString::number(value->rootId)},{"guideId",QString::number(store.library(value->id)->guideId)},{"documents",store.notes(value->id).size()},{"theme","starsea"}}).toJson(QJsonDocument::Compact)<<Qt::endl;
        return settings.status()==QSettings::NoError?0:1;
    }
    if (linkProjectDocs) {
        QString report;
        const bool ok = DocumentImporter::linkRecentProjectDocs(
            QStringLiteral("D:/代码玩具测试"), 60, &report);
        QTextStream(stdout) << report << Qt::endl;
        return ok ? 0 : 1;
    }

    app.setProperty("openStyleLibraryOnLaunch", !testProfile && !benchmarkProfile
        && QSettings().value("styles/showOnNextLaunch").toBool());
    MainWindow window(&database);
    window.setProperty("suppressTrayNotifications", benchmarkProfile || testProfile);
    if(backgroundLaunch)window.showMinimized();else window.show();
    QTimer::singleShot(400, &window, &MainWindow::showStorageMigrationResult);
    if (startupBenchmark)
        QTimer::singleShot(2500, &app, &QCoreApplication::quit);
    if (backgroundBenchmark) {
        QTimer::singleShot(450, &window, &QWidget::close);
        QTimer::singleShot(4500, &app, &QCoreApplication::quit);
    }
    return app.exec();
}

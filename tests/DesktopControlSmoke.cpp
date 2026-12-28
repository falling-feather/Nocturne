#include "Database.h"
#include "DataLocation.h"
#include "ManagedStorage.h"
#include "WorkspaceStore.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <iostream>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);app.setOrganizationName("FeatherNoteTests");
    app.setApplicationName("Control-"+QUuid::createUuid().toString(QUuid::Id128));QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir fixture(QDir::tempPath()+"/NocturneControlTest-"+QUuid::createUuid().toString(QUuid::Id128)+"-XXXXXX");
    const auto data=fixture.filePath("data");QDir().mkpath(data);
    app.setProperty("nocturneDataDirectory",data);app.setProperty("automationProfile",true);
    QString error;bool ok=true;
    const auto check=[&](bool valid,const char* name){if(!valid){ok=false;std::cerr<<"FAIL CONTROL: "<<name<<'\n';}};
    qint64 note=0;
    {Database db;check(db.open(&error),"fixture database opens");note=db.createNote("control fixture","<p>original body</p>","original body",&error);}
    const auto settings=fixture.filePath("location.ini");
    {QSettings config(settings,QSettings::IniFormat);config.setValue("storage/directory",data);config.sync();}
    const bool update=app.arguments().contains("--update");
    QString executable=app.arguments().value(1);
    if(update){
        std::cerr<<"CONTROL stage: isolated runtime\n";
        const auto daily=fixture.filePath("Nocturne-desktop");ContentCopyOptions options;options.skipGenerated=false;
        int files=0;qint64 bytes=0;
        check(ManagedStorage::copyTree(QFileInfo(executable).absolutePath(),daily,options,&files,&bytes,&error),"isolated runtime copies");
        executable=QDir(daily).filePath("Nocturne.exe");
        const auto offscreen=QDir(QLibraryInfo::path(QLibraryInfo::PluginsPath)).filePath("platforms/qoffscreen.dll");
        if(!QFileInfo(QDir(daily).filePath("platforms/qoffscreen.dll")).exists())
            check(QFile::copy(offscreen,QDir(daily).filePath("platforms/qoffscreen.dll")),"isolated offscreen plugin copies");
    }
    auto env=QProcessEnvironment::systemEnvironment();env.insert("NOCTURNE_ALLOW_TEST_PROFILE","1");env.insert("QT_QPA_PLATFORM","offscreen");
    const auto call=[&](const QStringList& arguments)->QJsonObject{
        QProcess process;process.setProcessEnvironment(env);
        auto args=arguments;args.append({"--location-settings",settings});process.start(executable,args);
        if(!process.waitForStarted(5000)||!process.waitForFinished(15000)){check(false,"headless helper completes");return {};}
        return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    };
    QProcess desktop;
    desktop.setProcessEnvironment(env);
    QJsonObject status;
    auto start = [&](bool background) {
        QStringList arguments{"--test-profile", "--location-settings", settings};
        if (background) arguments << "--background";
        desktop.start(executable, arguments);
        check(desktop.waitForStarted(5000), "isolated desktop starts");
        for (int i = 0; i < 30; ++i) {
            status = call({"--control","status"});
            if (status.value("ok").toBool()) break;
            QThread::msleep(100);
        }
        check(status.value("ok").toBool() && status.value("pid").toInteger() == desktop.processId(),
              "status identifies the real desktop process");
    };
    start(false);
    check(!call({"--control","unsupported"}).value("ok").toBool(),"unsupported maintenance command is refused");
    check(call({"--control","save"}).value("state").toString()=="saved","background save completes without window interaction");
    if(update){
        std::cerr<<"CONTROL stage: failed backup recovery, then update\n";
        const auto runUpdate=[&](bool expected){
            QProcess updater;updater.setProcessEnvironment(env);
            updater.start(qEnvironmentVariable("NOCTURNE_TEST_PWSH","pwsh.exe"),{"-NoProfile","-File",app.arguments()[2],"-PackageDirectory",QFileInfo(app.arguments()[1]).absolutePath(),
                "-ApplicationDirectory",QFileInfo(executable).absolutePath(),"-LocationSettings",settings});
            check(updater.waitForStarted(5000)&&updater.waitForFinished(120000),"automatic update script finishes");
            if(expected&&updater.exitCode()!=0)std::cerr<<updater.readAllStandardError().toStdString();
            check((updater.exitCode()==0)==expected,"automatic update returns the expected result");
            for(int i=0;i<20;++i){status=call({"--control","status"});if(status.value("ok").toBool())break;QThread::msleep(100);}
            check(status.value("ok").toBool(),"desktop runs after maintenance completion or a refused update");
        };
        QFile blocker(QDir(data).filePath("backups"));check(blocker.open(QIODevice::WriteOnly),"backup failure fixture creates");blocker.write("test-owned blocker");blocker.close();
        runUpdate(false);check(QFile::remove(blocker.fileName()),"only the test-owned blocker is removed");
        runUpdate(true);
        status=call({"--control","status"});check(status.value("ok").toBool()&&status.value("pid").toInteger()!=desktop.processId(),"updated desktop restarted with a new process");
    }
    check(call({"--control","quit-for-update"}).value("ok").toBool(),"safe quit is acknowledged");
    if(!update)check(desktop.waitForFinished(5000)&&desktop.exitCode()==0,"desktop exits normally after the acknowledgement");
    else QThread::msleep(1000);
    check(call({"--control","status"}).value("code").toString()=="not_running","stopped desktop is reported without opening a window");
    if (!update && ok) {
        Database probe;
        check(probe.open(&error), "check reading state with independent connection");
        WorkspaceStore store(probe);
        const auto lastOpened = store.activity(note).openedAt;
        check(lastOpened.isValid(), "ordinary launch opens the current note");
        start(true);
        check(call({"--control","save"}).value("state").toString() == "saved",
              "minimal background session still acknowledges saving");
        check(call({"--control","quit-for-update"}).value("ok").toBool()
              && desktop.waitForFinished(5000) && desktop.exitCode() == 0,
              "background session can exit normally without creating the editor");
        check(store.activity(note).openedAt == lastOpened, "background restart does not change recent notes");
    }
    const auto backup=call({"--backup-data"});check(backup.value("ok").toBool()&&QFileInfo::exists(backup.value("backup").toString()+"/notebook.sqlite3"),"headless consistent backup creates");
    {Database db;check(db.open(&error)&&db.note(note)&&db.note(note)->plainText=="original body","notes remain intact after maintenance");}
    if(desktop.state()!=QProcess::NotRunning){call({"--control","quit-for-update"});desktop.waitForFinished(5000);}
    std::cerr<<(ok?"PASS":"FAIL")<<": background control"<<(update?" and automatic update":"")<<'\n';return ok?0:1;
}

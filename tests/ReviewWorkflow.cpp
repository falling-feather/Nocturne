#include "Database.h"
#include "MainWindow.h"
#include "MemoryLibrary.h"
#include "WorkspaceStore.h"
#include "SourceFile.h"
#include "NoteEditor.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <windows.h>

namespace {
void settle(int milliseconds){QEventLoop loop;QTimer::singleShot(milliseconds,&loop,&QEventLoop::quit);loop.exec();}
QJsonObject content(const QJsonObject& result){const auto entries=result.value("content").toArray();return entries.isEmpty()?QJsonObject():QJsonDocument::fromJson(entries.first().toObject().value("text").toString().toUtf8()).object();}
}
bool runReviewWorkflowTests(Database& database,MainWindow& window,const QString& output)
{
    bool ok=true;QString error;
    auto check=[&](bool valid,const char* name){if(!valid){ok=false;std::cerr<<"FAIL REVIEW: "<<name<<'\n';}};
    MemoryLibraryStore memory(database);WorkspaceStore history(database);
    const auto library=memory.ensureCodexLibrary(&error);if(!library){check(false,"library creates");return false;}
    memory.setEnabled(library->id,true,&error);
    qint64 parent=0;for(const auto& group:memory.groups(library->id))if(group.name==MemoryLibraryStore::sectionName(MemorySection::Projects))parent=group.id;
    QTemporaryDir sources;const auto source=sources.filePath(QStringLiteral("观察整理.md"));
    const auto original=QByteArray::fromHex("efbbbf")+QStringLiteral("# 城市声音整理（演示样例）\r\n\r\n本资料为虚构样例，不代表真实采集。\r\n\r\n| 条目 | 状态 |\r\n| 河岸片段 | 待核实 |\r\n| 林间片段 | 待核实 |\r\n").toUtf8();
    {QFile file(source);check(file.open(QIODevice::WriteOnly)&&file.write(original)==original.size(),"source fixture saves");}
    QProcess server;auto environment=QProcessEnvironment::systemEnvironment();environment.insert("NOCTURNE_ALLOW_TEST_PROFILE","1");server.setProcessEnvironment(environment);
    server.start(QDir(QCoreApplication::applicationDirPath()).filePath("Nocturne.exe"),{"--mcp","--library",library->id,"--data-directory",database.dataDirectory()});
    check(server.waitForStarted(5000),"real MCP starts in the UUID profile");int sequence=0;
    auto rpc=[&](const QString& method,const QJsonObject& parameters){
        server.write(QJsonDocument(QJsonObject{{"jsonrpc","2.0"},{"id",++sequence},{"method",method},{"params",parameters}}).toJson(QJsonDocument::Compact)+'\n');server.waitForBytesWritten(1000);
        QByteArray response;for(int i=0;i<40&&!response.contains('\n');++i){server.waitForReadyRead(250);response+=server.readAllStandardOutput();}
        return QJsonDocument::fromJson(response.trimmed()).object().value("result").toObject();
    };
    auto call=[&](const QString& name,const QJsonObject& arguments=QJsonObject()){return content(rpc("tools/call",{{"name",name},{"arguments",arguments}}));};
    rpc("initialize",{{"protocolVersion","2025-11-25"}});call("read_guide");call("read_overview");
    const auto imported=call("import_folder",{{"root",sources.path()},{"parent_id",QString::number(parent)},{"name",QStringLiteral("声音资料（测试样例）")},{"storage","managed"}});
    const auto group=imported.value("group").toObject().value("id").toString().toLongLong();
    const auto notes=database.listNoteSummaries({},nullptr,group);check(imported.value("status")=="completed"&&notes.size()==1,"stdio imports a managed document");
    if(notes.size()!=1){server.closeWriteChannel();server.waitForFinished(2000);return false;}
    const qint64 id=notes.first().id;const auto linked=database.linkedSource(id);
    check(linked&&linked->sourcePath!=source,"managed reading uses the saved copy");
    auto* search=window.findChild<QLineEdit*>("searchEdit");search->setText(QStringLiteral("观察整理"));settle(380);
    auto* editor=window.findChild<QPlainTextEdit*>("sourceEditor");
    auto read=call("read_note",{{"id",QString::number(id)}});
    const auto proposed=QStringLiteral("# 城市声音整理（演示样例）\n\n本资料为虚构样例，不代表真实采集。\n\n| 条目 | 状态 |\n| --- | --- |\n| 河岸片段 | 待核实 |\n| 林间片段 | 待核实 |\n\n## 下一步\n核实录音来源，再补充采集依据。\n");
    const auto pending=call("propose_edit",{{"id",QString::number(id)},{"expected_hash",read.value("expected_hash")},{"markdown",proposed}});
    const auto pendingId=pending.value("proposal_id").toString();check(!pendingId.isEmpty(),"AI only queues a suggestion");
    auto review=[&](const std::function<void(QDialog*)>& inspect){
        bool seen=false;QTimer driver,timeout;timeout.setSingleShot(true);
        QObject::connect(&driver,&QTimer::timeout,&window,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(dialog&&dialog->objectName()=="memoryLibraryDialog"&&!seen){seen=true;inspect(dialog);}});
        QObject::connect(&timeout,&QTimer::timeout,&window,[&]{check(false,"review dialog times out");if(auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget()))dialog->reject();});
        driver.start(20);timeout.start(8000);window.findChild<QAction*>("memoryLibraryAction")->trigger();driver.stop();timeout.stop();check(seen,"real review controls open");
    };
    review([&](QDialog* dialog){
        dialog->findChild<QTabWidget*>()->setCurrentIndex(2);auto* list=dialog->findChild<QListWidget*>("memoryProposals");list->setCurrentRow(0);
        auto* destination=dialog->findChild<QLabel*>("memoryReviewDestination");
        check(destination&&destination->text().contains(QStringLiteral("夜航副本")),"review explicitly identifies the write destination");
        const HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(linked->sourcePath.utf16()),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        check(handle!=INVALID_HANDLE_VALUE,"only the test copy is locked against writes");
        editor->appendPlainText("USER_UNSAVED_MUST_SURVIVE");
        dialog->findChild<QPushButton*>("applyMemoryProposalButton")->click();
        check(editor->toPlainText().contains("USER_UNSAVED_MUST_SURVIVE"),"a save failure does not replace the user's pending draft with AI text");
        check(!memory.proposal(pendingId).isEmpty(),"failed application leaves the suggestion pending");
        if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
        dialog->accept();
    });
    settle(1200);
    check(SourceFile::read(source)->bytes==original,"the original remains byte-identical");
    memory.finishProposal(pendingId,"rejected",&error);
    read=call("read_note",{{"id",QString::number(id)}});
    const auto accepted=call("propose_edit",{{"id",QString::number(id)},{"expected_hash",read.value("expected_hash")},{"markdown",proposed}});
    review([&](QDialog* dialog){dialog->findChild<QTabWidget*>()->setCurrentIndex(2);dialog->findChild<QListWidget*>("memoryProposals")->setCurrentRow(0);
        check(dialog->grab().save(QDir(output).filePath("review-managed.png")),"isolated review evidence saves");
        dialog->findChild<QPushButton*>("applyMemoryProposalButton")->click();dialog->accept();});
    const auto after=call("read_note",{{"id",QString::number(id)}});
    check(after.value("markdown").toString().contains(QStringLiteral("核实录音来源"))&&memory.proposal(accepted.value("proposal_id").toString()).isEmpty(),"confirmed content is saved and read back through MCP");
    check(SourceFile::read(source)->bytes==original,"confirmed managed edits preserve the original");
    check(history.versions(id).size()>=2,"the pre-application state remains in history");
    server.closeWriteChannel();check(server.waitForFinished(3000),"the test MCP exits normally");
    std::cerr<<(ok?"PASS":"FAIL")<<": isolated review workflow\n";return ok;
}

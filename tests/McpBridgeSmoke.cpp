#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#ifdef Q_OS_WIN
#include <io.h>
#include <fcntl.h>
#endif

namespace {
void append(const QString& path,const QByteArray& text){QFile f(path);if(f.open(QIODevice::WriteOnly|QIODevice::Append))f.write(text+'\n');}
QByteArray read(const QString& path){QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();}
QJsonObject request(int id,const QString& method,const QJsonObject& params={}) {
    return {{"jsonrpc","2.0"},{"id",id},{"method",method},{"params",params}};
}
int worker(const QStringList& args) {
    const auto root=args.value(args.indexOf("--data-directory")+1);
    append(root+"/starts",QByteArray::number(QCoreApplication::applicationPid()));
    QFile input,output;input.open(stdin,QIODevice::ReadOnly);output.open(stdout,QIODevice::WriteOnly);
    bool initialized=false;
    while(true){
        auto line=input.readLine();if(line.isEmpty())break;
        const auto r=QJsonDocument::fromJson(line).object();if(!r.contains("id"))continue;
        const auto method=r.value("method").toString();QJsonObject response{{"jsonrpc","2.0"},{"id",r.value("id")}};
        if(method=="initialize"){initialized=true;response.insert("result",QJsonObject{{"protocolVersion","2024-11-05"}});}
        else if(!initialized)response.insert("error",QJsonObject{{"code",-32002}});
        else if(method=="crash_write"){append(root+"/writes","once");return 9;}
        else response.insert("result",QJsonObject{{"method",method},{"params",r.value("params")},
            {"worker",QString::number(QCoreApplication::applicationPid())},{"scope",args.value(args.indexOf("--library")+1)}});
        output.write(QJsonDocument(response).toJson(QJsonDocument::Compact)+'\n');output.flush();
    }
    append(root+"/exits",QByteArray::number(QCoreApplication::applicationPid()));return 0;
}
QJsonObject exchange(QProcess& process,const QJsonObject& request) {
    process.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');process.waitForBytesWritten(2000);
    QElapsedTimer clock;clock.start();while(!process.canReadLine()&&clock.elapsed()<8000){if(!process.waitForReadyRead(500)&&process.state()==QProcess::NotRunning)break;}
    return QJsonDocument::fromJson(process.readLine()).object();
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
#endif
    if(app.arguments().contains("--mcp"))return worker(app.arguments());
    bool ok=true;auto check=[&](bool valid,const char* message){if(!valid){ok=false;std::cerr<<"FAIL BRIDGE: "<<message<<'\n';}};
    QTemporaryDir directory;check(directory.isValid(),"isolated fixture creates");
    const auto bridge=directory.filePath("NocturneMcp.exe");
    check(QFile::copy(QDir(app.applicationDirPath()).filePath("NocturneMcp.exe"),bridge),"transport fixture copies");
    check(QFile::copy(app.applicationFilePath(),directory.filePath("Nocturne.exe")),"isolated fake worker copies");
    QProcess process;auto env=QProcessEnvironment::systemEnvironment();env.insert("NOCTURNE_ALLOW_TEST_PROFILE","1");env.insert("NOCTURNE_MCP_IDLE_MS","150");process.setProcessEnvironment(env);
    process.start(bridge,{"--mcp","--library","only-this-library","--data-directory",directory.path()});
    check(process.waitForStarted(),"transport starts");
    QThread::msleep(250);check(read(directory.filePath("starts")).isEmpty(),"idle transport does not start any backend");
    const auto init=exchange(process,request(1,"initialize",{{"protocolVersion","2024-11-05"}}));
    check(init.value("id")==1&&init.contains("result"),"initial handshake forwards unchanged");
    // The host may pause between initialize and its first request.
    auto waitForExit=[&](const QByteArray& pid) {
        if(pid.isEmpty()) return false;
        QElapsedTimer timeout;timeout.start();
        while(timeout.elapsed()<5000){
            if(read(directory.filePath("exits")).split('\n').contains(pid)) return true;
            QThread::msleep(30);
        }
        return false;
    };
    check(waitForExit(read(directory.filePath("starts")).trimmed()),"initial worker exits before tools/list");
    const auto first=exchange(process,request(2,"tools/list"));
    const auto firstPid=first.value("result").toObject().value("worker");
    check(waitForExit(firstPid.toString().toUtf8())&&process.state()==QProcess::Running,
          "the worker that served tools/list exits on idle while the client remains connected");
    const auto second=exchange(process,request(3,"tools/call",{{"text",QStringLiteral("星海 · λ · 🌙")}}));
    const auto result=second.value("result").toObject();
    check(result.value("worker")!=firstPid&&!result.isEmpty(),"cold call restarts and reinitializes a new backend");
    check(result.value("scope")=="only-this-library"&&result.value("params").toObject().value("text")==QStringLiteral("星海 · λ · 🌙"),"scope arguments and UTF8 content survive restarts");
    const auto large=exchange(process,request(30,"tools/call",{{"text",QString(180000,QLatin1Char('x'))}}));
    check(large.value("result").toObject().value("params").toObject().value("text").toString().size()==180000,"frames larger than the read chunk remain intact");
    process.write(QJsonDocument(request(4,"ping")).toJson(QJsonDocument::Compact)+'\n');
    const auto pipelined=exchange(process,request(5,"tools/list"));
    check(pipelined.value("id")==4,"pipelined requests retain FIFO replies");
    QElapsedTimer timeout;timeout.start();while(!process.canReadLine()&&timeout.elapsed()<5000)process.waitForReadyRead(500);
    check(QJsonDocument::fromJson(process.readLine()).object().value("id")==5,"second pipelined reply is not lost");
    const auto failure=exchange(process,request(6,"crash_write"));
    check(failure.value("id")==6&&failure.contains("error"),"worker crash returns a bounded error for the active request");
    check(exchange(process,request(7,"ping")).contains("result"),"subsequent request can recover a failed backend");
    check(read(directory.filePath("writes"))=="once\n","a possibly committed write is never replayed automatically");
    process.closeWriteChannel();check(process.waitForFinished(5000)&&process.exitCode()==0,"EOF normally closes backend and transport");
    QProcess batch;batch.setProcessEnvironment(env);batch.start(bridge,{"--mcp","--library","only-this-library","--data-directory",directory.path()});
    check(batch.waitForStarted(),"batch transport starts");
    for(auto r:{request(101,"initialize"),request(102,"tools/list"),request(103,"ping")})batch.write(QJsonDocument(r).toJson(QJsonDocument::Compact)+'\n');
    batch.closeWriteChannel();check(batch.waitForFinished(5000)&&batch.exitCode()==0,"EOF drains already accepted requests before exiting");
    const auto replies=batch.readAllStandardOutput().split('\n');
    check(replies.size()>=4&&QJsonDocument::fromJson(replies[2]).object().value("id")==103,"batch receives every queued reply");
    std::cout<<(ok?"MCP bridge tests passed":"MCP bridge tests failed")<<std::endl;return ok?0:1;
}

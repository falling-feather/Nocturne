#include "DesktopControl.h"
#include "BackupManager.h"
#include "DataLocation.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTextStream>
#include <QTimer>
#include <limits>
#include <memory>

namespace {
bool supported(const QString& action){return QStringList{"status","save","quit-for-update"}.contains(action);}
}

QString DesktopControl::endpoint(const QString& directory)
{
    const auto identity=QDir::homePath()+'\n'+QFileInfo(directory).canonicalFilePath().toCaseFolded();
    return "Nocturne-Control-v"+QString::number(ProtocolVersion)+'-'+QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(),QCryptographicHash::Sha256).toHex().left(32));
}
bool DesktopControl::updateInProgress()
{
    const QFileInfo directory(QCoreApplication::applicationDirPath());
    QFile marker(directory.dir().filePath(directory.fileName()+".update.lock"));
    return marker.exists()&&!marker.open(QIODevice::ReadOnly);
}
bool DesktopControl::listen(const QString& directory,Handler handler,QString* error)
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);m_server.setMaxPendingConnections(4);
    connect(&m_server,&QLocalServer::newConnection,this,[this,handler]{
        while(m_server.hasPendingConnections()){
            auto* socket=m_server.nextPendingConnection();socket->setParent(this);
            socket->setReadBufferSize(4097);
            auto input=std::make_shared<QByteArray>();
            auto timer=new QTimer(socket);timer->setSingleShot(true);timer->start(5000);
            connect(timer,&QTimer::timeout,socket,[socket]{socket->abort();socket->deleteLater();});
            connect(socket,&QLocalSocket::disconnected,socket,&QObject::deleteLater);
            connect(socket,&QLocalSocket::readyRead,this,[socket,input,handler,timer]{
                *input+=socket->readAll();
                if(input->size()>4096){socket->abort();return;}
                if(!input->contains('\n'))return;
                timer->stop();QJsonParseError parse;
                const auto request=QJsonDocument::fromJson(input->left(input->indexOf('\n')),&parse).object();
                const auto action=request.value("action").toString();
                QJsonObject reply;
                if(parse.error!=QJsonParseError::NoError||request.value("protocol").toInt()!=ProtocolVersion||!supported(action))
                    reply={{"ok",false},{"code","invalid_request"},{"reason",QStringLiteral("不支持的后台请求。")}};
                else reply=handler(action);
                reply.insert("protocol",ProtocolVersion);
                socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact)+'\n');
                socket->flush();socket->disconnectFromServer();
            });
        }
    });
    if(m_server.listen(endpoint(directory)))return true;
    if(error)*error=m_server.errorString();return false;
}
int DesktopControl::runClient(int argc,char** argv,bool backup)
{
    QCoreApplication app(argc,argv);app.setOrganizationName("FeatherNote");app.setApplicationName("FeatherNote");
    app.setApplicationVersion(NOCTURNE_VERSION);
    const auto args=app.arguments();
    const int settings=args.indexOf("--location-settings");
    if(settings>=0&&qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE")==1&&settings+1<args.size())
        app.setProperty("nocturneLocationSettingsFile",args[settings+1]);
    auto finish=[](QJsonObject result,int failure=4){result.insert("protocol",ProtocolVersion);
        QTextStream(stdout)<<QJsonDocument(result).toJson(QJsonDocument::Compact)<<Qt::endl;
        return result.value("ok").toBool()?0:failure;};
    if(DataLocation::migrationPending())return finish({{"ok",false},{"code","busy"},{"retryable",true},
        {"reason",QStringLiteral("资料目录仍在迁移，未开始应用更新。")}});
    QString error;const auto directory=DataLocation::current(&error);
    if(directory.isEmpty())return finish({{"ok",false},{"code","data_unavailable"},{"reason",error}});
    if(backup){
        const auto result=BackupManager(directory).create(BackupKind::Manual,QDateTime::currentDateTimeUtc(),std::numeric_limits<int>::max());
        return finish({{"ok",result.success},{"code",result.success?"backed_up":"backup_failed"},
            {"backup",result.directory},{"dataDirectory",directory},{"reason",result.error}});
    }
    const int at=args.indexOf("--control");
    const auto action=at>=0&&at+1<args.size()?args[at+1]:QString();
    if(!supported(action))
        return finish({{"ok",false},{"code","invalid_request"},{"reason",QStringLiteral("请使用 status、save 或 quit-for-update。")}});
    QLocalSocket socket;socket.connectToServer(endpoint(directory));
    if(!socket.waitForConnected(1500))return finish({{"ok",false},{"code","not_running"},
        {"reason",QStringLiteral("桌面应用未运行或尚未提供后台接口。")}},3);
    socket.write(QJsonDocument(QJsonObject{{"protocol",ProtocolVersion},{"action",action}}).toJson(QJsonDocument::Compact)+'\n');socket.flush();
    QByteArray response;QElapsedTimer elapsed;elapsed.start();
    while(!response.contains('\n')&&elapsed.elapsed()<15000){
        response+=socket.readAll();
        if(response.size()>64*1024)break;
        if(response.contains('\n'))break;
        if(!socket.waitForReadyRead(int(15000-elapsed.elapsed()))&&socket.state()==QLocalSocket::UnconnectedState)break;
    }
    QJsonParseError parse;const auto reply=QJsonDocument::fromJson(response.trimmed(),&parse).object();
    if(parse.error!=QJsonParseError::NoError||reply.value("protocol").toInt()!=ProtocolVersion||!reply.contains("ok"))
        return finish({{"ok",false},{"code","invalid_response"},{"reason",QStringLiteral("后台接口未返回有效结果，未执行强制退出。")}});
    return finish(reply);
}

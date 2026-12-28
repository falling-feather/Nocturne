#pragma once
#include <QObject>
#include <QJsonObject>
#include <QLocalServer>
#include <functional>

class DesktopControl final : public QObject {
public:
    static constexpr int ProtocolVersion=1;
    using Handler=std::function<QJsonObject(const QString&)>;
    explicit DesktopControl(QObject* parent=nullptr):QObject(parent){}
    bool listen(const QString& directory,Handler handler,QString* error);
    static QString endpoint(const QString& directory);
    static bool updateInProgress();
    static int runClient(int argc,char** argv,bool backup=false);
private:
    QLocalServer m_server;
};

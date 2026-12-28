#include "ReviewTarget.h"
#include "Database.h"
#include "ManagedStorage.h"
#include "NocturneStyle.h"
#include <QFileInfo>
#include <QLabel>
#include <QVBoxLayout>

ReviewTarget::ReviewTarget(const QString& prefix,QWidget* parent):QWidget(parent)
{
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
    m_title=new QLabel(this);m_title->setObjectName(prefix+"ReviewTarget");m_title->setTextFormat(Qt::PlainText);m_title->setWordWrap(true);
    m_destination=new QLabel(this);m_destination->setObjectName(prefix+"ReviewDestination");m_destination->setTextFormat(Qt::PlainText);m_destination->setWordWrap(true);
    layout->addWidget(m_title);layout->addWidget(m_destination);hide();
}
void ReviewTarget::setEntry(Database& database,const QJsonObject& entry)
{
    if(entry.isEmpty()){hide();m_confirmation=QStringLiteral("确认并应用");return;}
    QString title=entry.value("title").toString();QString destination;
    bool original=false;
    if(entry.value("type").toString()=="project"){
        const auto id=entry.value("folder_id").toString().toLongLong();
        for(const auto& folder:database.listFolders())if(folder.id==id){title=folder.name;break;}
        destination=QStringLiteral("更新项目阶段与依据；不会改写文档正文。");m_confirmation=QStringLiteral("确认更新项目状态");
    }else{
        const auto source=database.linkedSource(entry.value("id").toString().toLongLong());
        if(source){
            const bool managed=ManagedStorage(database).containing(source->sourcePath).has_value();
            original=!managed;
            destination=managed?QStringLiteral("保存位置：夜航副本 · 原文件保持不变")
                               :QStringLiteral("保存位置：关联原文件 · 确认后将写回原件");
            destination+=QStringLiteral("\n文件：")+QFileInfo(source->sourcePath).fileName();
            m_destination->setToolTip(source->sourcePath);
            m_confirmation=managed?QStringLiteral("确认更新夜航副本"):QStringLiteral("确认写回原文件");
        }else{
            destination=QStringLiteral("保存位置：夜航笔记 · 应用前版本保留在航迹");
            m_destination->setToolTip(QString());m_confirmation=QStringLiteral("确认更新夜航笔记");
        }
    }
    m_title->setText(QStringLiteral("本次更新：")+title);m_destination->setText(destination);
    auto palette=m_destination->palette();palette.setColor(QPalette::WindowText,original?NocturneUi::theme().heading:NocturneUi::theme().muted);m_destination->setPalette(palette);show();
}

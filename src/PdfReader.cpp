#include "PdfReader.h"
#include "PdfDocument.h"
#include "StylePreview.h"
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QShowEvent>
#include <QHideEvent>

PdfReader::PdfReader(QWidget* parent):QWidget(parent)
{
    setObjectName("pdfReader");
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);
    auto* row=new QHBoxLayout;m_status=new QLabel(QStringLiteral("PDF · 只读阅读"));
    m_status->setObjectName("pdfReaderStatus");m_status->setWordWrap(true);row->addWidget(m_status,1);
    auto* reload=new QPushButton(QStringLiteral("重新加载"));reload->setObjectName("reloadPdfButton");
    row->addWidget(reload);layout->addLayout(row);
    m_preview=new StylePreview(this);m_preview->setObjectName("pdfWebPreview");layout->addWidget(m_preview,1);
    connect(reload,&QPushButton::clicked,this,[this]{m_preview->stop();load(m_path);});
    connect(m_preview,&StylePreview::loaded,this,[this]{m_status->setText(QStringLiteral("PDF · 可翻页、缩放、旋转和查找 · 文件保持只读"));});
    connect(m_preview,&StylePreview::failed,this,[this](const QString& error){m_status->setText(QStringLiteral("PDF 预览未完成：")+error);});
}
void PdfReader::load(const QString& path)
{
    suspend();m_path.clear();QString error;
    const auto reference=PdfDocument::inspect(path,&error,false);
    if(!reference){m_status->setText(error);return;}
    m_path=reference->path;resume();
}
void PdfReader::suspend(){m_preview->stop();}
void PdfReader::resume()
{
    if(m_path.isEmpty()||!isVisible()||window()->isMinimized())return;
    if(QGuiApplication::platformName()!="windows"){
        m_status->setText(QStringLiteral("当前图形环境不能显示内嵌 PDF；文件关联保持。"));return;
    }
    m_status->setText(QStringLiteral("正在加载 PDF…"));m_preview->startPdf(m_path);
}
void PdfReader::showEvent(QShowEvent* event){QWidget::showEvent(event);resume();}
void PdfReader::hideEvent(QHideEvent* event){suspend();QWidget::hideEvent(event);}

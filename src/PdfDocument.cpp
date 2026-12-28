#include "PdfDocument.h"
#include "ManagedStorage.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

std::optional<PdfDocument::Reference> PdfDocument::inspect(const QString& path,QString* error,bool contentHash)
{
    if(error)error->clear();
    const auto fail=[&](const QString& text)->std::optional<Reference>{if(error)*error=text;return {};};
    if(ManagedStorage::hasPathLink(path))return fail(QStringLiteral("PDF 路径包含链接，未读取。"));
    const QFileInfo info(path);
    if(!info.isFile())return fail(QStringLiteral("PDF 源文件不存在，已有资料登记保留。"));
    if(info.size()>128*1024*1024)return fail(QStringLiteral("PDF 超过单文件 128 MiB 阅读上限。"));
    QFile file(info.canonicalFilePath());
    if(!file.open(QIODevice::ReadOnly))return fail(file.errorString());
    if(!file.peek(1024).contains("%PDF-"))return fail(QStringLiteral("文件没有 PDF 头标识，未作为 PDF 导入。"));
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if(contentHash&&(!digest.addData(&file)||file.error()!=QFile::NoError))return fail(file.errorString());
    return Reference{info.canonicalFilePath(),contentHash?digest.result():QByteArray(),info.size()};
}
void PdfDocument::describe(const Reference& reference,QString* html,QString* plain)
{
    const auto text=QStringLiteral("PDF 文档：%1\n%2 MiB · 只读阅读\n可在夜航中翻页、缩放和查找；扫描页不自动识别为文字。")
        .arg(QFileInfo(reference.path).fileName()).arg(reference.bytes/1048576.0,0,'f',2);
    if(plain)*plain=text;
    if(html)*html="<p>"+text.toHtmlEscaped().replace('\n',"</p><p>")+"</p>";
}

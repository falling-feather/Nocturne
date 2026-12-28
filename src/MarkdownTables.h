#pragma once
#include <QString>
class QTextDocument;
namespace MarkdownTables {
// Preview-only compatibility for consecutive, fully bounded pipe rows.
void setMarkdown(QTextDocument& document,const QString& markdown);
}

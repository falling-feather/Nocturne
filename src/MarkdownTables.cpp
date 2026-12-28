#include "MarkdownTables.h"
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QTextDocument>
#include <QTextTable>
#include <QTextCursor>
#include <QGuiApplication>
#include <QPalette>
#include <QUuid>
#include <QStringList>

namespace {
QStringList cells(const QString& source)
{
    if(source.startsWith("    ")||source.startsWith('\t'))return {};
    const auto line=source.trimmed();
    if(!line.startsWith('|')||!line.endsWith('|'))return {};
    QStringList result;QString cell;
    int ticks=0;
    for(int i=1;i<line.size();++i){
        const auto ch=line[i];
        if(ch=='\\'&&i+1<line.size()){cell+=ch;cell+=line[++i];continue;}
        if(ch=='`'){
            int end=i;while(end<line.size()&&line[end]=='`')++end;
            const int count=end-i;
            if(!ticks)ticks=count;else if(ticks==count)ticks=0;
            cell+=line.mid(i,count);i=end-1;continue;
        }
        if(ch=='|'&&!ticks){result.append(cell.trimmed());cell.clear();}
        else cell+=ch;
    }
    if(!cell.isEmpty()||ticks||result.size()<2||result.size()>16)return {};
    return result;
}
}
void MarkdownTables::setMarkdown(QTextDocument& document,const QString& markdown)
{
    struct Table { QString marker; QList<QStringList> rows; };
    QList<Table> tables;
    auto lines=markdown.split('\n');
    QStringList output;
    QChar fence;int fenceWidth=0;
    static const QRegularExpression fenced("^ {0,3}(`{3,}|~{3,})(.*)$");
    static const QRegularExpression divider("^:?-{3,}:?$");
    for(int at=0;at<lines.size();){
        const auto match=fenced.match(lines[at]);
        if(match.hasMatch()){
            const auto mark=match.captured(1);
            if(fence.isNull()){fence=mark[0];fenceWidth=mark.size();}
            else if(mark[0]==fence&&mark.size()>=fenceWidth&&match.captured(2).trimmed().isEmpty())fence=QChar();
            output.append(lines[at++]);continue;
        }
        if(!fence.isNull()){output.append(lines[at++]);continue;}
        QList<QStringList> rows;
        int end=at,count=0;bool consistent=true;
        while(end<lines.size()){
            const auto row=cells(lines[end]);
            if(row.isEmpty())break;
            if(!rows.isEmpty()&&row.size()!=rows.first().size())consistent=false;
            if(count++<1001)rows.append(row);++end;
        }
        bool standard=false;
        if(rows.size()>1){standard=true;for(const auto& cell:rows[1])standard&=divider.match(cell).hasMatch();}
        // Leave ambiguous single rows, inconsistent blocks and standard tables to Markdown.
        if(rows.size()<2||count>1000||standard||!consistent){
            if(end==at)output.append(lines[at++]);
            else while(at<end)output.append(lines[at++]);
            continue;
        }
        const auto marker="NocturneTable"+QUuid::createUuid().toString(QUuid::Id128);
        tables.append({marker,rows});output.append("\n"+marker+"\n");at=end;
    }
    document.setMarkdown(output.join('\n'),QTextDocument::MarkdownDialectGitHub);
    for(auto it=tables.crbegin();it!=tables.crend();++it){
        auto cursor=document.find(it->marker);
        if(cursor.isNull())continue;
        cursor.removeSelectedText();
        QTextTableFormat format;format.setHeaderRowCount(0);
        auto* table=cursor.insertTable(it->rows.size(),it->rows.first().size(),format);
        for(int row=0;row<it->rows.size();++row)for(int col=0;col<it->rows[row].size();++col)
            table->cellAt(row,col).firstCursorPosition().insertFragment(QTextDocumentFragment::fromMarkdown(it->rows[row][col],QTextDocument::MarkdownDialectGitHub));
    }
    const auto style=[&](auto&& self,QTextFrame* frame)->void{
        for(auto* child:frame->childFrames()){
            if(auto* table=qobject_cast<QTextTable*>(child)){
                auto format=table->format();format.setBorder(1);format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                format.setBorderBrush(QGuiApplication::palette().color(QPalette::Mid));
                format.setBorderCollapse(true);format.setCellPadding(8);format.setCellSpacing(0);
                format.setWidth(QTextLength(QTextLength::PercentageLength,100));
                format.setColumnWidthConstraints(QVector<QTextLength>(table->columns(),QTextLength(QTextLength::PercentageLength,100.0/table->columns())));
                table->setFormat(format);
            }
            self(self,child);
        }
    };
    style(style,document.rootFrame());
}

#include "DiffView.h"
#include "NocturneStyle.h"
#include <QFontDatabase>
#include <QPainter>
#include <QPaintEvent>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>

class DiffGutter final : public QWidget {
public:
    explicit DiffGutter(DiffView* view):QWidget(view),m_view(view){}
    void paintEvent(QPaintEvent* event) override {m_view->paintGutter(event);}
private: DiffView* m_view;
};
namespace {
QColor blend(QColor base,QColor tint,int amount){return QColor((base.red()*(100-amount)+tint.red()*amount)/100,
    (base.green()*(100-amount)+tint.green()*amount)/100,(base.blue()*(100-amount)+tint.blue()*amount)/100);}
}
DiffView::DiffView(QWidget* parent):QPlainTextEdit(parent),m_gutter(new DiffGutter(this))
{
    setReadOnly(true);setFont(QFont("Consolas",11));
    setLineWrapMode(QPlainTextEdit::WidgetWidth);setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    connect(this,&QPlainTextEdit::textChanged,this,&DiffView::decorate);
    connect(this,&QPlainTextEdit::updateRequest,this,[this](const QRect& rect,int dy){
        if(dy)m_gutter->scroll(0,dy);else m_gutter->update(0,rect.y(),m_gutter->width(),rect.height());
    });
    decorate();
}
void DiffView::resizeEvent(QResizeEvent* event)
{
    QPlainTextEdit::resizeEvent(event);
    const auto rect=contentsRect();m_gutter->setGeometry(rect.left(),rect.top(),2*m_columnWidth,rect.height());
}
void DiffView::decorate()
{
    m_rows.clear();QList<QTextEdit::ExtraSelection> selections;
    const auto& theme=NocturneUi::theme();const bool dark=theme.paper.lightness()<128;
    const QColor red=dark?QColor("#ffb3b3"):QColor("#8e2034"),green=dark?QColor("#a5e1bb"):QColor("#146b3c");
    const auto background=[&](QChar kind,int amount){return blend(theme.paper,kind=='-'?QColor("#df536c"):QColor("#39b776"),amount);};
    const auto mark=[&](QTextBlock block,int from,int length,QColor bg,QColor fg,bool full){
        if(length<=0&&!full)return;
        QTextEdit::ExtraSelection selection;selection.cursor=QTextCursor(block);
        selection.cursor.setPosition(block.position()+from);
        if(!full)selection.cursor.setPosition(block.position()+from+length,QTextCursor::KeepAnchor);
        selection.format.setBackground(bg);selection.format.setForeground(fg);
        selection.format.setProperty(QTextFormat::FullWidthSelection,full);selections.append(selection);
    };
    static const QRegularExpression header("^@@ -(\\d+)(?:,\\d+)? \\+(\\d+)(?:,\\d+)? @@");
    int oldLine=0,newLine=0,largest=0;bool hunk=false;
    QList<QTextBlock> removed,added;
    const auto inlineChanges=[&]{
        for(int i=0;i<std::min(removed.size(),added.size());++i){
            const auto before=removed[i].text().mid(1),after=added[i].text().mid(1);
            int first=0,tail=0;
            while(first<before.size()&&first<after.size()&&before[first]==after[first])++first;
            while(tail<before.size()-first&&tail<after.size()-first&&before[before.size()-tail-1]==after[after.size()-tail-1])++tail;
            mark(removed[i],first+1,before.size()-first-tail,background('-',38),red,false);
            mark(added[i],first+1,after.size()-first-tail,background('+',38),green,false);
        }
        removed.clear();added.clear();
    };
    for(auto block=document()->begin();block.isValid();block=block.next()){
        const auto text=block.text();const auto match=header.match(text);Row row;
        if(match.hasMatch()){inlineChanges();oldLine=match.captured(1).toInt();newLine=match.captured(2).toInt();hunk=true;
            mark(block,0,text.size(),blend(theme.paper,theme.accent,12),theme.accent,true);}
        else if(hunk&&!text.isEmpty()&&(text[0]==' '||text[0]=='-'||text[0]=='+')){
            row.kind=text[0];if(row.kind!='+')row.before=oldLine++;if(row.kind!='-')row.after=newLine++;
            if(row.kind==' '){inlineChanges();}
            else{
                if(row.kind=='-'&&!added.isEmpty())inlineChanges();
                mark(block,0,text.size(),background(row.kind,dark?16:10),row.kind=='-'?red:green,true);
                (row.kind=='-'?removed:added).append(block);
            }
        }else{inlineChanges();hunk=false;}
        largest=std::max({largest,row.before,row.after});m_rows.append(row);
    }
    inlineChanges();setExtraSelections(selections);
    m_columnWidth=std::max(36,fontMetrics().horizontalAdvance(QString::number(largest))+12);
    setViewportMargins(2*m_columnWidth,0,0,0);
    const auto rect=contentsRect();m_gutter->setGeometry(rect.left(),rect.top(),2*m_columnWidth,rect.height());m_gutter->update();
}
void DiffView::paintGutter(QPaintEvent* event)
{
    QPainter painter(m_gutter);const auto& theme=NocturneUi::theme();painter.fillRect(event->rect(),theme.panel);painter.setFont(font());
    painter.setPen(theme.border);painter.drawLine(m_gutter->width()-1,0,m_gutter->width()-1,height());
    auto block=firstVisibleBlock();
    while(block.isValid()){
        const int top=int(blockBoundingGeometry(block).translated(contentOffset()).top());
        if(top>event->rect().bottom())break;
        const int index=block.blockNumber();
        if(index<m_rows.size()){
            const auto& row=m_rows[index];painter.setPen(theme.muted);
            if(row.before)painter.drawText(0,top,m_columnWidth-6,fontMetrics().height(),Qt::AlignRight|Qt::AlignVCenter,QString::number(row.before));
            if(row.after)painter.drawText(m_columnWidth,top,m_columnWidth-6,fontMetrics().height(),Qt::AlignRight|Qt::AlignVCenter,QString::number(row.after));
        }
        block=block.next();
    }
}

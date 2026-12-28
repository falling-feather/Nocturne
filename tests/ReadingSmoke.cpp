#include "MathSupport.h"
#include "TextDiff.h"
#include "DiffView.h"
#include <QTextTable>
#include <QTextBlock>
#include <QDir>
#include <iostream>

bool runReadingTests(const QString& outputDirectory)
{
    bool ok=true;
    auto check=[&](bool valid,const char* name){if(!valid){ok=false;std::cerr<<"FAIL READING: "<<name<<'\n';}};
    QTextDocument preview;
    auto table=[&]()->QTextTable*{for(auto* frame:preview.rootFrame()->childFrames())if(auto* result=qobject_cast<QTextTable*>(frame))return result;return nullptr;};
    MathSupport::setMarkdown(preview,QStringLiteral("## 导航\n\n| 项目甲 | 待审阅 | 资料整理 |\n| 项目乙 | 制作中 | 阅读工具 |\n\n结尾"));
    if(table())std::cerr<<"READING table rows="<<table()->rows()<<" columns="<<table()->columns()<<" header="<<table()->format().headerRowCount()<<'\n';
    else std::cerr<<"READING frames="<<preview.rootFrame()->childFrames().size()<<'\n';
    check(table()&&table()->rows()==2&&table()->columns()==3&&table()->format().headerRowCount()==0,"headerless table keeps every row as data");
    check(preview.toPlainText().contains(QStringLiteral("结尾")),"text after table remains");
    MathSupport::setMarkdown(preview,"| A | B |\n| --- | --- |\n| c | d |\n");
    check(table()&&table()->rows()==2,"standard Markdown table remains intact");
    MathSupport::setMarkdown(preview,"```txt\n| a | b |\n| c | d |\n```\n");
    check(!table()&&preview.toPlainText().contains("| a | b |"),"fenced code remains literal");
    MathSupport::setMarkdown(preview,"| a | b |\n| c | d | e |\n| f | g | h |\n");
    check(!table(),"inconsistent row widths do not convert a misleading suffix");
    MathSupport::setMarkdown(preview,"| `a|b` | **bold** |\n| c\\|d | $x_i$ |\n");
    check(table()&&table()->columns()==2&&preview.toPlainText().contains("a|b")&&preview.toPlainText().contains("c|d"),"escaped and code-span pipes do not split columns");
    QStringList before,after;
    for(int i=0;i<4000;++i){before.append(QString("context %1").arg(i));after.append(before.last());}
    after[2]="changed one";after[3872]="changed two";
    const auto diff=TextDiff::unified(before.join('\n'),after.join('\n'));
    check(diff.count("@@ ")==2&&!diff.contains("context 30\n")&&diff.contains("-context 2\n")&&diff.contains("+changed two"),"large diff keeps two small accurate contextual hunks");
    DiffView view;view.resize(1000,620);view.setPlainText(diff);view.show();
    check(view.extraSelections().size()>=6,"diff has deletion, addition and character highlights");
    check(view.grab().save(QDir(outputDirectory).filePath("Nocturne-diff.png")),"diff screenshot saves");
    std::cerr<<(ok?"PASS":"FAIL")<<": reading and visual diff\n";return ok;
}

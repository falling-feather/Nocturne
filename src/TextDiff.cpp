#include "TextDiff.h"
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <QHash>

namespace {
struct Edit { QChar kind; QString text; };
void compare(const QStringList& a,int first,int end,const QStringList& b,int next,int stop,QList<Edit>& edits,int depth=0)
{
    while(first<end&&next<stop&&a[first]==b[next])edits.append({' ',a[first++]}),++next;
    int tail=0;
    while(end-tail>first&&stop-tail>next&&a[end-tail-1]==b[stop-tail-1])++tail;
    const int n=end-tail-first,m=stop-tail-next;
    if(qint64(n+1)*(m+1)<=2000000){
        QVector<int> lengths((n+1)*(m+1));
        auto cell=[&](int i,int j)->int&{return lengths[i*(m+1)+j];};
        for(int i=n-1;i>=0;--i)for(int j=m-1;j>=0;--j)
            cell(i,j)=a[first+i]==b[next+j]?cell(i+1,j+1)+1:std::max(cell(i+1,j),cell(i,j+1));
        int i=0,j=0;
        while(i<n||j<m){
            if(i<n&&j<m&&a[first+i]==b[next+j]){edits.append({' ',a[first+i++]});++j;}
            else if(i<n&&(j==m||cell(i+1,j)>=cell(i,j+1)))edits.append({'-',a[first+i++]});
            else edits.append({'+',b[next+j++]});
        }
    }else{
        // Unique unchanged lines anchor large files without an unbounded LCS matrix.
        QHash<QString,int> oldCounts,newCounts,positions;
        if(depth<8){
            for(int i=first;i<end-tail;++i)++oldCounts[a[i]];
            for(int j=next;j<stop-tail;++j){++newCounts[b[j]];positions[b[j]]=j;}
        }
        QList<QPair<int,int>> candidates;
        for(int i=first;i<end-tail;++i)if(oldCounts.value(a[i])==1&&newCounts.value(a[i])==1)candidates.append({i,positions[a[i]]});
        QList<int> tails,previous(candidates.size(),-1);
        for(int i=0;i<candidates.size();++i){
            auto at=std::lower_bound(tails.begin(),tails.end(),candidates[i].second,[&](int index,int value){return candidates[index].second<value;});
            const int rank=int(at-tails.begin());if(rank)previous[i]=tails[rank-1];
            if(at==tails.end())tails.append(i);else *at=i;
        }
        QList<int> anchors;
        if(!tails.isEmpty())for(int i=tails.last();i>=0;i=previous[i])anchors.prepend(i);
        int left=first,right=next;
        for(int at:anchors){const auto anchor=candidates[at];compare(a,left,anchor.first,b,right,anchor.second,edits,depth+1);
            edits.append({' ',a[anchor.first]});left=anchor.first+1;right=anchor.second+1;}
        if(anchors.isEmpty()){
            for(int i=first;i<end-tail;++i)edits.append({'-',a[i]});
            for(int j=next;j<stop-tail;++j)edits.append({'+',b[j]});
        }else compare(a,left,end-tail,b,right,stop-tail,edits,depth+1);
    }
    for(int i=end-tail;i<end;++i)edits.append({' ',a[i]});
}
}

QString TextDiff::unified(
    const QString& before, const QString& after, const QString& beforeName, const QString& afterName)
{
    if (before == after)
        return QStringLiteral("没有内容变化。\n");
    const auto a = before.split('\n'), b = after.split('\n');
    QString output = "--- " + beforeName + "\n+++ " + afterName + "\n";
    QList<Edit> edits;compare(a,0,int(a.size()),b,0,int(b.size()),edits);
    QList<QPair<int,int>> hunks;
    constexpr int context=3;
    for(int i=0;i<edits.size();++i)if(edits[i].kind!=' '){
        const int start=std::max(0,i-context),end=std::min(int(edits.size()),i+context+1);
        if(!hunks.isEmpty()&&start<=hunks.last().second)hunks.last().second=end;
        else hunks.append({start,end});
    }
    int cursor=0,oldLine=1,newLine=1;
    for(const auto& hunk:hunks){
        while(cursor<hunk.first){if(edits[cursor].kind!='+')++oldLine;if(edits[cursor].kind!='-')++newLine;++cursor;}
        int removed=0,added=0;
        for(int i=hunk.first;i<hunk.second;++i){removed+=edits[i].kind!='+';added+=edits[i].kind!='-';}
        output+=QStringLiteral("@@ -%1,%2 +%3,%4 @@\n").arg(removed?oldLine:oldLine-1).arg(removed).arg(added?newLine:newLine-1).arg(added);
        for(;cursor<hunk.second;++cursor){const auto& edit=edits[cursor];output+=edit.kind+edit.text+'\n';if(edit.kind!='+')++oldLine;if(edit.kind!='-')++newLine;}
    }
    return output;
}

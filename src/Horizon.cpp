#include "Appearance.h"
#include "NocturneStyle.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRadialGradient>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
QColor alpha(QColor color, int a)
{
    color.setAlpha(qBound(0, a, 255));
    return color;
}

void flare(QPainter& p, QPointF center, qreal size, QColor tone)
{
    QPainterPath path;
    path.moveTo(0,-size);
    path.quadTo(0,0,size,0);
    path.quadTo(0,0,0,size);
    path.quadTo(0,0,-size,0);
    path.quadTo(0,0,0,-size);
    p.save();
    p.translate(center);
    p.scale(.76,1);
    p.fillPath(path,tone);
    p.restore();
}

void glow(QPainter& p, QPointF center, qreal radius, QColor light)
{
    QRadialGradient g(center,radius);
    g.setColorAt(0, light);
    g.setColorAt(.4, alpha(light, light.alpha()/3));
    g.setColorAt(1, alpha(light,0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(center,radius,radius);
}

// The sky, headlands and reflections are drawn once for each display size.
// The fixed seed keeps stars and highlights still during repainting.
void renderScene(QPainter& p, const QSize& size, const QColor& background)
{
    using namespace NocturneUi;
    const bool day = theme().id == "moonlight";
    const bool green = theme().id == "harbor";
    const bool blue = theme().id == "starsea";
    const QColor lit = blue ? QColor("#def7ff") : day ? QColor("#fffdf4") : QColor("#ffedc7");
    const QColor haze = day ? QColor("#f0dec0") : green ? QColor("#6baba4") :
        blue ? QColor("#5089cd") : QColor("#a18079");
    const QColor zenith = day ? QColor("#b8cde0") : green ? QColor("#174349") :
        blue ? QColor("#192e66") : QColor("#192f50");
    const QColor far = day ? QColor("#879fb3") : green ? QColor("#28616a") : QColor("#36547b");
    const QColor near = day ? QColor("#607d90") : green ? QColor("#103a42") : QColor("#162e4e");
    const QColor ink = day ? QColor("#36546c") : green ? QColor("#082329") : QColor("#09182e");
    const QColor stars = day ? QColor("#61809a") : QColor("#d7eaff");
    const qreal sx=size.width()/320., sy=size.height()/216.;
    p.scale(sx,sy);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0,0,0,151);
    sky.setColorAt(0,background);
    sky.setColorAt(.20,background);
    sky.setColorAt(.68,zenith);
    sky.setColorAt(1,haze);
    p.fillRect(QRectF(0,0,320,152),sky);
    quint32 noise = 7309;
    auto random = [&] { noise = noise*1664525u+1013904223u; return (noise>>8)/16777216.; };
    for (int i=0;i<149;++i) {
        const QPointF point(320*random(), 6+130*random());
        const qreal dot = .28+.68*random();
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(stars,int((50+150*random())*qMin(1.,point.y()/36.))));
        p.drawEllipse(point,dot,dot);
    }

    // Celestial arcs describe a single centre below the waterline.
    p.setBrush(Qt::NoBrush);
    for (int i=0;i<12;++i) {
        const qreal radius=188+5.4*i;
        const QRectF orbit(87-radius,264-radius,radius*2,radius*2);
        QLinearGradient fade(8,10,308,130);
        fade.setColorAt(0,alpha(stars,15));
        fade.setColorAt(.36,alpha(stars,i%4==1?70:26));
        fade.setColorAt(.80,alpha(theme().accent,i%4==1?92:46));
        fade.setColorAt(1,alpha(stars,4));
        p.setPen(QPen(fade,i%4==1?.92:.65));
        p.drawArc(orbit,34*16,92*16);
        const qreal angle=qDegreesToRadians(40+random()*74);
        const QPointF at(87+radius*std::cos(angle),264-radius*std::sin(angle));
        if(i%3==1) flare(p,at,3.6,lit);
        else {
            p.setPen(Qt::NoPen);
            p.setBrush(alpha(lit,196));
            p.drawEllipse(at,1.05,1.05);
            p.setBrush(Qt::NoBrush);
        }
    }
    flare(p,{268,47},4.1,stars);
    flare(p,{49,96},2.9,lit);
    flare(p,{178,52},3.5,stars);
    p.save();
    p.translate(114,102);
    // Keep the moon round even when the landscape is shortened.
    p.scale(qMin(sx,sy)/sx,qMin(sx,sy)/sy);
    glow(p,{0,0},106,alpha(lit,70));
    glow(p,{0,0},52,alpha(lit,115));
    glow(p,{0,0},32,alpha(lit,160));
    QLinearGradient moon(-10,-20,12,18);
    moon.setColorAt(0,QColor("#fffef5"));
    moon.setColorAt(1,lit);
    p.setBrush(moon);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(),19,19);
    p.setBrush(alpha(haze,30));
    for(int i=0;i<22;++i){
        const qreal a=random()*6.2831853,r=4+random()*11, dot=.3+random()*2.9;
        p.drawEllipse(QPointF(std::cos(a)*r,std::sin(a)*r),dot,dot);
    }
    p.restore();
    p.setPen(Qt::NoPen);
    for(int i=0;i<17;++i){
        const qreal x=random()*320, y=112+random()*30;
        p.fillRect(QRectF(x,y,12+random()*55,.4+random()*.75),alpha(lit,42));
    }

    QPainterPath ridge;
    ridge.moveTo(0,122);ridge.lineTo(33,126);ridge.lineTo(60,136);ridge.lineTo(79,137);
    ridge.lineTo(96,144);ridge.lineTo(120,146);ridge.lineTo(147,140);ridge.lineTo(166,134);
    ridge.lineTo(174,135);ridge.lineTo(206,122);ridge.lineTo(211,122);ridge.lineTo(237,117);
    ridge.lineTo(261,122);ridge.lineTo(301,107);ridge.lineTo(320,108);ridge.lineTo(320,155);
    ridge.lineTo(0,155);ridge.closeSubpath();
    p.fillPath(ridge,alpha(far,190));
    QPainterPath headland;
    headland.moveTo(0,111);headland.lineTo(14,119);headland.lineTo(24,119);
    headland.lineTo(38,128);headland.lineTo(56,132);headland.lineTo(66,140);
    headland.lineTo(94,147);headland.lineTo(100,152);headland.lineTo(0,152);
    headland.closeSubpath();
    p.fillPath(headland,near);
    QLinearGradient water(0,149,0,216);
    water.setColorAt(0,day?QColor("#abc4d0"):green?QColor("#2a6471"):QColor("#345b83"));
    water.setColorAt(.55,day?QColor("#88a7ba"):zenith);
    water.setColorAt(1,day?QColor("#7593aa"):ink);
    p.fillRect(QRectF(0,149,320,67),water);
    glow(p,{114,146},72,alpha(lit,95));
    for(int i=0;i<300;++i) {
        const qreal x=random()*320, y=149+random()*67;
        p.fillRect(QRectF(x,y,random()*22+1,random()*.7+.25),alpha(i%2?stars:ink,12+int(random()*54)));
    }
    for(int i=0;i<95;++i){
        const qreal d=random(),y=149+65*d;
        const qreal w=(1-d)*14+random()*9;
        const qreal x=114+(random()-.5)*(27+d*44)-w/2;
        p.fillRect(QRectF(x,y,w,.5+random()*1.1),alpha(lit,int((1.-.86*d)*(74+random()*165))));
    }
    QPainterPath shore;
    shore.moveTo(179,152);shore.lineTo(212,145);shore.lineTo(230,136);
    shore.lineTo(246,134);shore.lineTo(256,129);shore.lineTo(274,128);
    shore.lineTo(281,122);shore.lineTo(296,117);shore.lineTo(320,97);
    shore.lineTo(320,162);shore.lineTo(281,159);shore.lineTo(258,154);
    shore.lineTo(232,155);shore.closeSubpath();
    p.fillPath(shore,ink);
    // A small headland light and its beam, angled back toward the moon.
    QLinearGradient beam(158,115,251,105);
    beam.setColorAt(0,alpha(lit,0)); beam.setColorAt(1,alpha(lit,120));
    p.setBrush(beam);p.drawPolygon(QPolygonF{{251,104},{154,100},{155,121},{251,107}});
    p.setBrush(near);p.drawPolygon(QPolygonF{{244,137},{248,107},{254,107},{258,137}});
    p.setBrush(alpha(lit,186));p.drawPolygon(QPolygonF{{245,134},{248,109},{251,109},{252,133}});
    p.fillRect(QRectF(246,107,10,2),ink);
    p.fillRect(QRectF(248,102,6,5),lit);
    p.setBrush(ink);p.drawPolygon(QPolygonF{{246,102},{251,97},{256,102}});
    glow(p,{250,105},16,alpha(lit,158));
    for (int i=0;i<9;++i)
        p.fillRect(QRectF(211+random()*102,137+random()*9,1.4,.95),alpha(lit,186));
    // The boat is drawn in silhouette with one thin moonlit sail.
    p.setBrush(ink);
    p.drawPolygon(QPolygonF{{138,171},{169,171},{163,175},{144,175}});
    p.fillRect(QRectF(153,143,1,29),ink);
    p.drawPolygon(QPolygonF{{152,145},{141,169},{152,169}});
    p.setBrush(alpha(lit,226));p.drawPolygon(QPolygonF{{155,149},{155,169},{165,169}});
    p.setBrush(alpha(ink,130));p.drawEllipse(QRectF(139,176,28,1.6));
    for(int i=0;i<22;++i)
        p.fillRect(QRectF(142+random()*18,176+random()*9,2+random()*10,.65),alpha(ink,115));
    QPainterPath left;
    left.moveTo(0,162);left.lineTo(12,166);left.lineTo(26,181);left.lineTo(45,189);
    left.lineTo(54,198);left.lineTo(87,206);left.lineTo(109,216);left.lineTo(0,216);left.closeSubpath();
    p.fillPath(left,ink);
    QPainterPath right;
    right.moveTo(235,216);right.lineTo(258,210);right.lineTo(278,208);right.lineTo(289,196);
    right.lineTo(320,183);right.lineTo(320,216);right.closeSubpath();p.fillPath(right,ink);
}
}

namespace NocturneUi {
void paintHorizon(QPainter& painter, const QRect& area, const QColor& sky, int intensity)
{
    if (area.isEmpty() || intensity <= 0) return;
    const qreal dpr=painter.device()->devicePixelRatioF();
    const auto key=QStringLiteral("horizon-%1-%2-%3-%4-%5")
        .arg(theme().id).arg(sky.rgba()).arg(area.width()).arg(area.height()).arg(dpr);
    QPixmap landscape;
    if (!QPixmapCache::find(key,&landscape)) {
        landscape = QPixmap(area.size()*dpr);
        landscape.setDevicePixelRatio(dpr);
        landscape.fill(sky);
        QPainter canvas(&landscape);
        renderScene(canvas,area.size(),sky);
        canvas.end();
        QPixmapCache::insert(key,landscape);
    }
    painter.save();
    painter.setOpacity(painter.opacity()*intensity/100.);
    painter.drawPixmap(area.topLeft(),landscape);
    painter.restore();
}

void paintOrbits(QPainter& p, const QRect& area, const QColor& color, int intensity)
{
    if (area.isEmpty() || intensity<=0) return;
    p.save();
    p.setClipRect(area,Qt::IntersectClip);
    p.translate(area.topLeft());
    p.scale(area.width()/340.,area.height()/100.);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(p.opacity()*intensity/100.);
    QLinearGradient stroke(0,0,340,0);
    stroke.setColorAt(0,alpha(color,0));
    stroke.setColorAt(.7,alpha(color,108));
    stroke.setColorAt(1,alpha(color,0));
    p.setBrush(Qt::NoBrush);
    for (int i=0;i<5;++i) {
        p.setPen(QPen(stroke,i==2?1.35:.65));
        const int offset=i*i*3;
        QPainterPath arc;
        arc.moveTo(0,52+offset);
        arc.cubicTo(131,100+offset,215,18+offset,337,-10+offset);
        p.drawPath(arc);
    }
    for (const auto& star : {QPointF(80,31),QPointF(213,53),QPointF(255,19),QPointF(267,71),QPointF(152,51)})
        flare(p,star,star.x()==213?6:3,color);
    p.setPen(Qt::NoPen);
    for(int i=0;i<26;++i) {
        p.setBrush(alpha(color,(i%5)*24+44));
        p.drawEllipse(QPointF(25+(i*223)%292,10+(i*31)%78),.95,1.1);
    }
    p.restore();
}

void paintMoonMark(QPainter& p, const QRect& area, const QColor& color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(area.center()+QPoint(1,1));
    const qreal scale=qMin(area.width(),area.height())/36.;
    p.scale(scale,scale);
    QPainterPath full, negative;
    full.addEllipse(QRectF(-14,-14,28,28));
    negative.addEllipse(QRectF(-7,-16,25,25));
    p.fillPath(full.subtracted(negative),color);
    flare(p,QPointF(6,-5),5.6,color);
    p.setPen(QPen(color,1.3,Qt::SolidLine,Qt::RoundCap));
    p.drawArc(QRect(-17,-11,35,21),196*16,135*16);
    p.restore();
}
}

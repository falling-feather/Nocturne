#include "Sky.h"

#include <QSettings>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
double wrap(double degrees)
{
    degrees = std::fmod(degrees, 360.);
    return degrees < 0 ? degrees + 360 : degrees;
}
double sine(double degrees) { return std::sin(qDegreesToRadians(degrees)); }
double cosine(double degrees) { return std::cos(qDegreesToRadians(degrees)); }
double daysSince2000(const QDateTime& moment)
{
    return moment.toMSecsSinceEpoch() / 86400000. + 2440587.5 - 2451545.;
}
double sunLongitude(double d)
{
    const double anomaly = 357.52911 + .98560028 * d;
    return 280.46646 + .98564736 * d + 1.9146 * sine(anomaly) + .02 * sine(2 * anomaly);
}
constexpr double Obliquity = 23.4393;

struct CatalogStar { double hours, dec, magnitude; const char* name; };
// J2000 positions rounded to about one arc minute, enough for a drawn chart.
const CatalogStar catalog[] = {
    // 0 Ursa Major
    {11.062,61.75,1.79,nullptr},{11.031,56.38,2.37,nullptr},{11.897,53.69,2.44,nullptr},{12.257,57.03,3.31,nullptr},
    {12.900,55.96,1.77,nullptr},{13.399,54.93,2.23,nullptr},{13.792,49.31,1.86,nullptr},
    // 7 Ursa Minor
    {2.530,89.26,1.98,"北极星"},{17.537,86.59,4.36,nullptr},{16.766,82.04,4.23,nullptr},{15.734,77.79,4.32,nullptr},
    {14.845,74.16,2.08,nullptr},{15.345,71.83,3.05,nullptr},{16.292,75.76,4.95,nullptr},
    // 14 Cassiopeia
    {.153,59.15,2.27,nullptr},{.675,56.54,2.23,nullptr},{.945,60.72,2.47,nullptr},{1.430,60.24,2.68,nullptr},{1.907,63.67,3.38,nullptr},
    // 19 Orion
    {5.919,7.41,.50,"参宿四"},{5.242,-8.20,.13,"参宿七"},{5.419,6.35,1.64,nullptr},{5.533,-.30,2.23,nullptr},
    {5.604,-1.20,1.70,nullptr},{5.679,-1.94,1.77,nullptr},{5.796,-9.67,2.09,nullptr},{5.585,9.93,3.33,nullptr},
    // 27 Canis Major
    {6.752,-16.72,-1.46,"天狼"},{6.378,-17.96,1.98,nullptr},{7.140,-26.39,1.84,nullptr},{6.977,-28.97,1.50,nullptr},{7.402,-29.30,2.45,nullptr},
    // 32 Canis Minor
    {7.655,5.22,.34,"南河三"},{7.453,8.29,2.90,nullptr},
    // 34 Gemini
    {7.577,31.89,1.58,nullptr},{7.755,28.03,1.14,"北河三"},{6.629,16.40,1.93,nullptr},{6.732,25.13,3.06,nullptr},
    {6.383,22.51,2.87,nullptr},{7.335,21.98,3.53,nullptr},
    // 40 Taurus
    {4.599,16.51,.85,"毕宿五"},{5.438,28.61,1.65,nullptr},{3.791,24.11,2.87,"昴宿"},{5.627,21.14,3.00,nullptr},
    {4.330,15.63,3.65,nullptr},{4.011,12.49,3.47,nullptr},{4.477,19.18,3.53,nullptr},
    // 47 Auriga
    {5.278,46.00,.08,"五车二"},{5.992,44.95,1.90,nullptr},{5.995,37.21,2.62,nullptr},{4.950,33.17,2.69,nullptr},
    // 51 Perseus
    {3.405,49.86,1.79,nullptr},{3.136,40.96,2.12,nullptr},{3.080,53.51,2.93,nullptr},{3.715,47.79,3.01,nullptr},
    {3.964,40.01,2.89,nullptr},{3.902,31.88,2.85,nullptr},
    // 57 Andromeda
    {.140,29.09,2.06,nullptr},{.655,30.86,3.28,nullptr},{1.162,35.62,2.05,nullptr},{2.065,42.33,2.26,nullptr},
    // 61 Pegasus
    {23.079,15.21,2.49,nullptr},{23.063,28.08,2.42,nullptr},{.221,15.18,2.84,nullptr},{22.691,10.83,3.40,nullptr},{21.736,9.88,2.39,nullptr},
    // 66 Aries, Cetus, Piscis Austrinus, Eridanus, Carina
    {2.120,23.46,2.00,nullptr},{1.911,20.81,2.64,nullptr},{.726,-17.99,2.02,nullptr},{3.038,4.09,2.53,nullptr},
    {22.961,-29.62,1.16,"北落师门"},{1.629,-57.24,.46,"水委一"},{6.399,-52.70,-.74,"老人"},
    // 73 Leo
    {10.139,11.97,1.35,"轩辕十四"},{10.122,16.76,3.49,nullptr},{10.333,19.84,2.08,nullptr},{10.278,23.42,3.44,nullptr},
    {9.879,26.01,3.88,nullptr},{9.764,23.77,2.98,nullptr},{11.235,20.52,2.56,nullptr},{11.818,14.57,2.13,nullptr},{11.237,15.43,3.34,nullptr},
    // 82 Virgo
    {13.420,-11.16,1.04,"角宿一"},{12.694,-1.45,2.74,nullptr},{12.927,3.40,3.38,nullptr},{13.036,10.96,2.83,nullptr},{13.578,-.60,3.37,nullptr},
    // 87 Bootes
    {14.261,19.18,-.05,"大角"},{14.750,27.07,2.37,nullptr},{15.258,33.31,3.47,nullptr},{15.032,40.39,3.50,nullptr},
    {14.535,38.31,3.03,nullptr},{14.530,30.37,3.58,nullptr},{13.911,18.40,2.68,nullptr},
    // 94 Corona Borealis
    {15.549,31.36,4.14,nullptr},{15.464,29.11,3.68,nullptr},{15.578,26.71,2.23,nullptr},{15.712,26.30,3.84,nullptr},
    {15.827,26.07,4.63,nullptr},{15.960,26.88,4.15,nullptr},
    // 100 Scorpius
    {16.490,-26.43,.96,"心宿二"},{16.353,-25.59,2.89,nullptr},{16.005,-22.62,2.32,nullptr},{16.091,-19.81,2.62,nullptr},
    {15.981,-26.11,2.89,nullptr},{16.598,-28.22,2.82,nullptr},{16.836,-34.29,2.29,nullptr},{16.864,-38.05,3.00,nullptr},
    {16.910,-42.36,3.62,nullptr},{17.203,-43.24,3.33,nullptr},{17.622,-43.00,1.87,nullptr},{17.793,-40.13,3.03,nullptr},
    {17.708,-39.03,2.41,nullptr},{17.560,-37.10,1.63,nullptr},
    // 114 Sagittarius
    {18.403,-34.38,1.85,nullptr},{18.350,-29.83,2.70,nullptr},{18.466,-25.42,2.81,nullptr},{18.761,-26.99,3.17,nullptr},
    {18.921,-26.30,2.05,nullptr},{19.116,-27.67,3.32,nullptr},{19.044,-29.88,2.60,nullptr},{18.097,-30.42,2.99,nullptr},
    // 122 Lyra
    {18.616,38.78,.03,"织女一"},{18.746,37.61,4.36,nullptr},{18.835,33.36,3.45,nullptr},{18.982,32.69,3.24,nullptr},{18.908,36.90,4.30,nullptr},
    // 127 Cygnus
    {20.690,45.28,1.25,"天津四"},{20.370,40.26,2.23,nullptr},{19.938,35.08,3.89,nullptr},{19.512,27.96,3.08,nullptr},
    {20.770,33.97,2.48,nullptr},{19.750,45.13,2.87,nullptr},
    // 133 Aquila
    {19.846,8.87,.77,"牛郎"},{19.771,10.61,2.72,nullptr},{19.922,6.41,3.71,nullptr},{19.090,13.86,2.99,nullptr},
    {19.425,3.11,3.36,nullptr},{19.104,-4.88,3.43,nullptr},{20.188,-.82,3.23,nullptr},
    // 140 Hercules
    {16.504,21.49,2.78,nullptr},{16.688,31.60,2.81,nullptr},{16.715,38.92,3.48,nullptr},{17.251,36.81,3.16,nullptr},{17.005,30.93,3.92,nullptr},
    // 145 Draco
    {17.943,51.49,2.23,nullptr},{17.507,52.30,2.79,nullptr},{17.146,65.71,3.17,nullptr},{16.400,61.51,2.74,nullptr},{14.073,64.38,3.65,nullptr},
    // 150 Cepheus
    {21.310,62.59,2.51,nullptr},{21.478,70.56,3.23,nullptr},{23.656,77.63,3.21,nullptr},{22.828,66.20,3.52,nullptr},{22.181,58.20,3.35,nullptr},
    // 155 Centaurus and Crux
    {14.660,-60.83,-.27,"南门二"},{14.064,-60.37,.61,"马腹一"},{12.443,-63.10,.77,nullptr},{12.795,-59.69,1.25,nullptr},
    {12.519,-57.11,1.63,nullptr},{12.252,-58.75,2.80,nullptr},{14.111,-36.37,2.06,nullptr},
    // 162 Corvus
    {12.263,-17.54,2.59,nullptr},{12.498,-16.52,2.95,nullptr},{12.573,-23.40,2.65,nullptr},{12.169,-22.62,3.00,nullptr},
    // 166 Single bright stars that keep empty regions legible
    {9.460,-8.66,1.98,nullptr},{15.283,-9.38,2.61,nullptr},{14.848,-16.04,2.75,nullptr},{17.582,12.56,2.07,nullptr},
    {17.173,-15.72,2.43,nullptr},{21.784,-16.13,2.85,nullptr},{12.934,38.32,2.89,nullptr},{5.545,-17.82,2.58,nullptr},{5.661,-34.07,2.65,nullptr}
};
}

namespace Sky {
const QList<Star>& stars()
{
    static const QList<Star> result = [] {
        QList<Star> list;
        for (const auto& s : catalog) list.append(Star{s.hours * 15, s.dec, s.magnitude, s.name});
        return list;
    }();
    return result;
}

const QList<Figure>& figures()
{
    static const QList<Figure> result{
        {0,1},{1,2},{2,3},{3,0},{3,4},{4,5},{5,6},
        {7,8},{8,9},{9,10},{10,11},{11,12},{12,13},{13,10},
        {14,15},{15,16},{16,17},{17,18},
        {19,21},{21,22},{22,23},{23,24},{24,19},{22,20},{24,25},{25,20},{19,26},{21,26},
        {27,28},{27,29},{29,30},{29,31}, {32,33},
        {34,35},{34,37},{37,38},{35,39},{39,36},
        {40,44},{44,45},{40,43},{44,46},{46,41},
        {47,48},{48,49},{49,41},{41,50},{50,47},
        {53,51},{51,54},{54,55},{55,56},{51,52},
        {57,58},{58,59},{59,60},
        {61,62},{62,57},{57,63},{63,61},{61,64},{64,65}, {66,67},
        {73,74},{74,75},{75,76},{76,77},{77,78},{75,79},{79,80},{80,81},{81,73},
        {82,83},{83,84},{84,85},{82,86},
        {87,88},{88,89},{89,90},{90,91},{91,92},{92,87},{87,93},
        {94,95},{95,96},{96,97},{97,98},{98,99},
        {103,102},{102,104},{102,101},{101,100},{100,105},{105,106},{106,107},{107,108},{108,109},{109,110},{110,111},{111,112},{112,113},
        {121,115},{115,114},{114,121},{115,116},{116,117},{117,115},{117,118},{118,119},{119,120},{120,117},{120,114},
        {122,123},{123,124},{124,125},{125,126},{126,123},
        {127,128},{128,129},{129,130},{131,128},{128,132},
        {134,133},{133,135},{134,136},{133,137},{137,138},{135,139},
        {140,141},{141,142},{142,143},{143,144},{144,141},
        {145,146},{145,147},{147,148},{148,149},
        {150,151},{151,152},{152,153},{153,154},{154,150},
        {155,156},{157,159},{158,160},
        {162,163},{163,164},{164,165},{165,162}
    };
    return result;
}

Observer observer()
{
    Observer place;
    // The clock's zone gives an honest longitude without asking for a location.
    place.longitude = std::clamp(QDateTime::currentDateTime().offsetFromUtc() / 3600. * 15, -180., 180.);
    bool valid = false;
    const double saved = QSettings().value("appearance/skyLatitude", 35).toDouble(&valid);
    if (valid) place.latitude = std::clamp(saved, -85., 85.);
    return place;
}

void setLatitude(double degrees)
{
    QSettings().setValue("appearance/skyLatitude", std::clamp(degrees, -85., 85.));
}

double siderealTime(const QDateTime& moment, double longitude)
{
    return wrap(280.46061837 + 360.98564736629 * daysSince2000(moment) + longitude);
}

Horizontal horizontal(const Equatorial& at, const QDateTime& moment, const Observer& place)
{
    const double hour = siderealTime(moment, place.longitude) - at.ra;
    const double up = sine(at.dec) * sine(place.latitude) + cosine(at.dec) * cosine(place.latitude) * cosine(hour);
    const double east = -cosine(at.dec) * sine(hour);
    const double north = sine(at.dec) * cosine(place.latitude) - cosine(at.dec) * sine(place.latitude) * cosine(hour);
    return {qRadiansToDegrees(std::asin(std::clamp(up, -1., 1.))), wrap(qRadiansToDegrees(std::atan2(east, north)))};
}

Equatorial fromEcliptic(double longitude, double latitude)
{
    const double y = sine(longitude) * cosine(Obliquity) - std::tan(qDegreesToRadians(latitude)) * sine(Obliquity);
    const double z = sine(latitude) * cosine(Obliquity) + cosine(latitude) * sine(Obliquity) * sine(longitude);
    return {wrap(qRadiansToDegrees(std::atan2(y, cosine(longitude)))), qRadiansToDegrees(std::asin(std::clamp(z, -1., 1.)))};
}

Equatorial fromGalactic(double longitude, double latitude)
{
    constexpr double poleRa = 192.8595, poleDec = 27.1283, node = 122.9319;
    const double z = sine(latitude) * sine(poleDec) + cosine(latitude) * cosine(poleDec) * cosine(node - longitude);
    const double y = cosine(latitude) * sine(node - longitude);
    const double x = sine(latitude) * cosine(poleDec) - cosine(latitude) * sine(poleDec) * cosine(node - longitude);
    return {wrap(poleRa + qRadiansToDegrees(std::atan2(y, x))), qRadiansToDegrees(std::asin(std::clamp(z, -1., 1.)))};
}

Equatorial sun(const QDateTime& moment)
{
    return fromEcliptic(sunLongitude(daysSince2000(moment)), 0);
}

Moon moon(const QDateTime& moment)
{
    const double d = daysSince2000(moment);
    const double mean = 218.3164477 + 13.17639648 * d, phase = 297.8501921 + 12.19074912 * d;
    const double solar = 357.5291092 + .98560028 * d, lunar = 134.9633964 + 13.06499295 * d;
    const double node = 93.2720950 + 13.22935024 * d;
    const double longitude = mean + 6.289 * sine(lunar) + 1.274 * sine(2 * phase - lunar) + .658 * sine(2 * phase)
        + .214 * sine(2 * lunar) - .186 * sine(solar) - .114 * sine(2 * node);
    const double latitude = 5.128 * sine(node) + .281 * sine(lunar + node) + .278 * sine(lunar - node)
        + .173 * sine(2 * phase - node);
    Moon result;
    result.position = fromEcliptic(longitude, latitude);
    result.elongation = wrap(longitude - sunLongitude(d));
    result.illumination = (1 - cosine(result.elongation)) / 2;
    return result;
}

Night night(const QDateTime& now, const Observer& place)
{
    if (horizontal(sun(now), now, place).altitude < -6) return {now, true};
    return {QDateTime(now.date(), QTime(21, 0)), false};
}

QDateTime moonCrossing(const QDateTime& from, const Observer& place, bool rising)
{
    auto above = [&](const QDateTime& t) { return horizontal(moon(t).position, t, place).altitude > -.4; };
    bool before = above(from);
    for (int minute = 5; minute <= 26 * 60; minute += 5) {
        const auto t = from.addSecs(minute * 60);
        const bool after = above(t);
        if (after != before && after == rising) return t;
        before = after;
    }
    return {};
}

QString phaseName(double elongation)
{
    const double e = wrap(elongation);
    if (e < 6 || e >= 354) return QStringLiteral("新月");
    if (e < 84) return QStringLiteral("蛾眉月");
    if (e < 96) return QStringLiteral("上弦月");
    if (e < 174) return QStringLiteral("盈凸月");
    if (e < 186) return QStringLiteral("满月");
    if (e < 264) return QStringLiteral("亏凸月");
    if (e < 276) return QStringLiteral("下弦月");
    return QStringLiteral("残月");
}

QString directionName(double azimuth)
{
    static const QStringList names{QStringLiteral("北"), QStringLiteral("东北"), QStringLiteral("东"), QStringLiteral("东南"),
        QStringLiteral("南"), QStringLiteral("西南"), QStringLiteral("西"), QStringLiteral("西北")};
    return names[int(wrap(azimuth + 22.5) / 45) % 8];
}
}

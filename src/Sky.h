#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

// Low-precision positional astronomy for the night view. Everything is
// computed on this computer from the clock; no location service or network.
namespace Sky {
struct Observer {
    double latitude = 35;   // degrees, north positive
    double longitude = 120; // degrees, east positive
};
struct Equatorial { double ra = 0, dec = 0; };            // degrees
struct Horizontal { double altitude = 0, azimuth = 0; };  // degrees, azimuth from north through east
struct Star {
    double ra = 0, dec = 0, magnitude = 0;
    const char* name = nullptr; // traditional Chinese name of the brightest stars
};
struct Figure { int from = 0, to = 0; };
struct Moon {
    Equatorial position;
    double elongation = 0;   // 0 new, 90 first quarter, 180 full, 270 last quarter
    double illumination = 0; // 0..1
};
// During daylight the view shows this evening instead of an empty sky.
struct Night {
    QDateTime moment;
    bool live = true;
};

const QList<Star>& stars();
const QList<Figure>& figures();

Observer observer();
void setLatitude(double degrees);

double siderealTime(const QDateTime& moment, double longitude);
Horizontal horizontal(const Equatorial& position, const QDateTime& moment, const Observer& place);
Equatorial fromEcliptic(double longitude, double latitude);
Equatorial fromGalactic(double longitude, double latitude);
Equatorial sun(const QDateTime& moment);
Moon moon(const QDateTime& moment);
Night night(const QDateTime& now, const Observer& place);

// Next time the moon crosses the horizon in the requested direction.
QDateTime moonCrossing(const QDateTime& from, const Observer& place, bool rising);
QString phaseName(double elongation);
QString directionName(double azimuth);
}

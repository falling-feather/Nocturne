#include "Sky.h"
#include <QCoreApplication>
#include <QTimeZone>
#include <cmath>
#include <iostream>

// Known moments of 2026, used to keep the drawn sky honest.
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("NocturneSkyTest");
    bool ok = true;
    auto check = [&](bool pass, const char* message) {
        if (!pass) std::cerr << "FAIL SKY: " << message << '\n';
        ok &= pass;
    };
    auto utc = [](int month, int day, int hour, int minute) {
        return QDateTime(QDate(2026, month, day), QTime(hour, minute), QTimeZone::UTC);
    };
    auto near = [](double a, double b, double tolerance) {
        return std::abs(std::remainder(a - b, 360.)) <= tolerance;
    };
    const auto newMoon = Sky::moon(utc(8, 12, 17, 37)), fullMoon = Sky::moon(utc(8, 28, 4, 18));
    check(near(newMoon.elongation, 0, 1.5) && newMoon.illumination < .01, "new moon of 12 August 2026");
    check(near(fullMoon.elongation, 180, 1.5) && fullMoon.illumination > .99, "full moon of 28 August 2026");
    check(Sky::phaseName(newMoon.elongation) == QStringLiteral("新月") && Sky::phaseName(fullMoon.elongation) == QStringLiteral("满月"),
          "phase names follow the elongation");
    const auto equinox = Sky::sun(utc(3, 20, 14, 46));
    check(std::abs(equinox.dec) < .1, "sun crosses the equator at the March equinox");

    const Sky::Observer place{40, 116};
    const Sky::Equatorial polaris{37.95, 89.26};
    for (int hour : {0, 7, 15})
        check(std::abs(Sky::horizontal(polaris, utc(5, 1, hour, 0), place).altitude - place.latitude) < 1,
              "Polaris stands at the observer's latitude");
    // Local solar noon in Beijing on the June solstice.
    const auto noon = Sky::horizontal(Sky::sun(utc(6, 21, 4, 18)), utc(6, 21, 4, 18), place);
    check(std::abs(noon.altitude - 73.4) < .7 && near(noon.azimuth, 180, 5), "midsummer sun culminates in the south");

    const auto rise = Sky::moonCrossing(utc(8, 28, 4, 0), place, true);
    check(rise.isValid() && std::abs(Sky::horizontal(Sky::moon(rise).position, rise, place).altitude) < 1.5,
          "moonrise lies on the horizon");
    check(!Sky::night(utc(6, 21, 4, 0), place).live && Sky::night(utc(6, 21, 16, 0), place).live,
          "daylight previews the coming evening");
    for (const auto& line : Sky::figures())
        check(line.from >= 0 && line.to >= 0 && line.from < Sky::stars().size() && line.to < Sky::stars().size(),
              "constellation lines join known stars");
    std::cerr << (ok ? "PASS" : "FAIL") << ": sky\n";
    return ok ? 0 : 1;
}

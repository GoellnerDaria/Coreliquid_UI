#include "core/BuiltinCurves.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace coreliquid {

namespace {

    // Measured in the pictures of MSI's Windows software in the driver repository,
    // pictures/{silent,balance,game}.png: the centre of each dot against a straight line
    // fitted through the grid. That gives temperatures to about 0.3 °C. Dots at round
    // speeds all sit 0.5 to 1 % too high, which is taken off again, so 29 reads as 28.
    //
    // - The middle chart is the pump. The titles of the other two are cut off ("Ventilateur
    //   du"). The left one is taken for the radiator fans: 591 rpm at 28 % fits a 2000 rpm
    //   radiator fan, while the right one still turns at 1027 rpm with 0 %. It is also the
    //   safer reading, as the left curve is never below the right one.
    // - The pictures show four to six dots per curve. The other points here are the ends of
    //   the drawn line at 0 and 100 °C, and one on a straight part where a seventh is needed.
    // - In Silent, both fan curves leave the picture at 100 °C still rising, without a dot.
    //   91 and 86 % are read off the line there, to about 1 %.
    constexpr FanCurves kSilent {
        .radiator
        = { { { 0, 0 }, { 49, 0 }, { 50, 28 }, { 60, 35 }, { 80, 50 }, { 90, 70 }, { 100, 91 } } },
        .waterblock
        = { { { 0, 0 }, { 49, 0 }, { 50, 20 }, { 60, 30 }, { 80, 40 }, { 90, 50 }, { 100, 86 } } },
        .pump = { { { 0, 50 }, { 49, 50 }, { 50, 50 }, { 60, 70 }, { 80, 100 }, { 90, 100 },
            { 100, 100 } } },
    };
    constexpr FanCurves kBalance {
        .radiator = { { { 0, 28 }, { 35, 28 }, { 40, 40 }, { 55, 55 }, { 70, 70 }, { 90, 100 },
            { 100, 100 } } },
        .waterblock = { { { 0, 20 }, { 35, 20 }, { 50, 32 }, { 60, 40 }, { 70, 50 }, { 95, 100 },
            { 100, 100 } } },
        .pump = { { { 0, 50 }, { 35, 50 }, { 40, 70 }, { 55, 85 }, { 70, 100 }, { 90, 100 },
            { 100, 100 } } },
    };
    constexpr FanCurves kGame {
        .radiator = { { { 0, 28 }, { 35, 28 }, { 40, 50 }, { 50, 70 }, { 60, 85 }, { 70, 100 },
            { 100, 100 } } },
        .waterblock = { { { 0, 20 }, { 35, 20 }, { 40, 40 }, { 55, 55 }, { 70, 70 }, { 90, 100 },
            { 100, 100 } } },
        .pump = { { { 0, 70 }, { 35, 70 }, { 40, 100 }, { 50, 100 }, { 60, 100 }, { 80, 100 },
            { 100, 100 } } },
    };

    /// For the curves above: the last point is hotter than the limit for full speed, and the
    /// first ones leave enough room below it.
    Curve raisedToLimits(const Curve &curve, FanGroup group)
    {
        std::vector<CurvePoint> points;
        for (const CurvePoint &point : curve) {
            if (point.temperature < kMaximumFullSpeedTemperature)
                points.push_back({ point.temperature, std::max(point.duty, minimumDuty(group)) });
        }
        points.push_back({ kMaximumFullSpeedTemperature, 100 });

        // Below its first point a curve stays level anyway
        while (points[0].duty == points[1].duty)
            points.erase(points.begin());

        // Spare points go where there is most room for them, rounded up to never cool less
        while (points.size() < kCurvePoints) {
            size_t end = 1;
            for (size_t i = 2; i < points.size(); ++i) {
                if (points[i].temperature - points[i - 1].temperature
                    > points[end].temperature - points[end - 1].temperature)
                    end = i;
            }
            const CurvePoint from = points[end - 1];
            const CurvePoint to = points[end];
            const int temperature = (from.temperature + to.temperature) / 2;
            const double duty = from.duty
                + double(to.duty - from.duty) * (temperature - from.temperature)
                    / (to.temperature - from.temperature);
            points.insert(points.begin() + end, { temperature, int(std::ceil(duty)) });
        }

        Curve raised;
        std::copy_n(points.begin(), kCurvePoints, raised.begin());
        return raised;
    }

} // namespace

std::optional<FanCurves> builtinCurves(Mode mode)
{
    switch (mode) {
    case Mode::Silent:
        return kSilent;
    case Mode::Balance:
        return kBalance;
    case Mode::Game:
        return kGame;
    case Mode::Customize:
    case Mode::Default:
    case Mode::Smart:
        break;
    }
    return std::nullopt;
}

std::optional<FanCurves> customCurvesLike(Mode mode)
{
    std::optional<FanCurves> curves = builtinCurves(mode);
    if (curves) {
        for (FanGroup group : { FanGroup::Radiator, FanGroup::Waterblock, FanGroup::Pump })
            curves->of(group) = raisedToLimits(curves->of(group), group);
    }
    return curves;
}

} // namespace coreliquid

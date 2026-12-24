#include "core/Curve.h"

#include <QCoreApplication>
#include <QStringList>

#include <algorithm>
#include <utility>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Curve", text);
    }

} // namespace

const Curve &FanCurves::of(FanGroup group) const
{
    switch (group) {
    case FanGroup::Radiator:
        break;
    case FanGroup::Waterblock:
        return waterblock;
    case FanGroup::Pump:
        return pump;
    }
    return radiator;
}

Curve &FanCurves::of(FanGroup group)
{
    return const_cast<Curve &>(std::as_const(*this).of(group));
}

QString groupName(FanGroup group)
{
    switch (group) {
    case FanGroup::Radiator:
        return tr("Radiator fans");
    case FanGroup::Waterblock:
        return tr("Waterblock fan");
    case FanGroup::Pump:
        return tr("Pump");
    }
    return { };
}

int minimumDuty(FanGroup group)
{
    return group == FanGroup::Pump ? kMinimumPumpDuty : kMinimumFanDuty;
}

QString validateCurve(const Curve &curve, FanGroup group)
{
    const QString name = groupName(group);
    for (int i = 0; i < kCurvePoints; ++i) {
        const CurvePoint &point = curve[i];
        if (point.temperature < 0 || point.temperature > 100)
            return tr("%1: temperatures must be between 0 and 100 °C.").arg(name);
        if (i > 0 && point.temperature <= curve[i - 1].temperature)
            return tr("%1: each point must be hotter than the one before it.").arg(name);
        if (point.duty > 100)
            return tr("%1: speed cannot be above 100%.").arg(name);
        if (point.duty < minimumDuty(group))
            return tr("%1: speed cannot be below %2%.").arg(name).arg(minimumDuty(group));
    }
    const CurvePoint &last = curve.back();
    if (last.duty != 100 || last.temperature > kMaximumFullSpeedTemperature)
        return tr("%1: the last point must be 100% at %2 °C or cooler.")
            .arg(name)
            .arg(kMaximumFullSpeedTemperature);
    return { };
}

QString validateCurves(const FanCurves &curves)
{
    QString reason = validateCurve(curves.radiator, FanGroup::Radiator);
    if (reason.isEmpty())
        reason = validateCurve(curves.waterblock, FanGroup::Waterblock);
    if (reason.isEmpty())
        reason = validateCurve(curves.pump, FanGroup::Pump);
    return reason;
}

PointLimits pointLimits(const Curve &curve, int index, FanGroup group)
{
    const bool isFirst = index == 0;
    const bool isLast = index == kCurvePoints - 1;
    PointLimits limits;
    limits.lowest.temperature = isFirst ? 0 : curve[index - 1].temperature + 1;
    limits.highest.temperature
        = isLast ? kMaximumFullSpeedTemperature : curve[index + 1].temperature - 1;
    limits.lowest.duty = isLast ? 100 : minimumDuty(group);
    limits.highest.duty = 100;
    return limits;
}

Curve movePoint(const Curve &curve, int index, CurvePoint to, FanGroup group)
{
    const PointLimits limits = pointLimits(curve, index, group);
    // Not std::clamp, which needs the limits in order, and in an invalid curve they may not be
    const auto within = [](int value, int lowest, int highest) {
        return std::max(lowest, std::min(value, highest));
    };
    Curve moved = curve;
    moved[index].temperature
        = within(to.temperature, limits.lowest.temperature, limits.highest.temperature);
    moved[index].duty = within(to.duty, limits.lowest.duty, limits.highest.duty);
    return moved;
}

FanCurves defaultFanCurves()
{
    FanCurves curves;
    curves.radiator = { { { 30, 25 }, { 40, 35 }, { 50, 45 }, { 60, 60 }, { 70, 75 }, { 75, 85 },
        { 80, 100 } } };
    curves.waterblock = { { { 30, 30 }, { 40, 40 }, { 50, 50 }, { 60, 60 }, { 70, 75 }, { 75, 85 },
        { 80, 100 } } };
    curves.pump = { { { 30, 60 }, { 40, 70 }, { 50, 75 }, { 60, 85 }, { 70, 100 }, { 75, 100 },
        { 80, 100 } } };
    return curves;
}

QString serializeCurve(const Curve &curve)
{
    QStringList points;
    for (const CurvePoint &point : curve)
        points << QStringLiteral("%1:%2").arg(point.temperature).arg(point.duty);
    return points.join(QLatin1Char(','));
}

std::optional<Curve> parseCurve(const QString &text)
{
    const QStringList points = text.split(QLatin1Char(','));
    if (points.size() != kCurvePoints)
        return std::nullopt;

    Curve curve;
    for (int i = 0; i < kCurvePoints; ++i) {
        const QStringList fields = points[i].split(QLatin1Char(':'));
        bool temperatureOk = false;
        bool dutyOk = false;
        if (fields.size() != 2)
            return std::nullopt;
        curve[i].temperature = fields[0].toInt(&temperatureOk);
        curve[i].duty = fields[1].toInt(&dutyOk);
        if (!temperatureOk || !dutyOk)
            return std::nullopt;
    }
    return curve;
}

} // namespace coreliquid

#include "core/Curve.h"

#include <QCoreApplication>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Curve", text);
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

    QString pointsToString(const Curve &curve, QChar separator)
    {
        QStringList points;
        for (const CurvePoint &point : curve)
            points << QStringLiteral("%1:%2").arg(point.temperature).arg(point.duty);
        return points.join(separator);
    }

} // namespace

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

QStringList curveCommands(const FanCurves &curves)
{
    const std::array<const Curve *, 5> zones = { &curves.radiator, &curves.radiator,
        &curves.radiator, &curves.waterblock, &curves.pump };
    QStringList commands;
    for (int zone = 0; zone < static_cast<int>(zones.size()); ++zone) {
        commands << QStringLiteral("CURVE %1 %2")
                        .arg(zone)
                        .arg(pointsToString(*zones[zone], QLatin1Char(' ')));
    }
    return commands;
}

QString serializeCurve(const Curve &curve)
{
    return pointsToString(curve, QLatin1Char(','));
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

#include "core/Readings.h"

#include <QCoreApplication>

namespace coreliquid {

namespace {

    const auto kNone = QStringLiteral("—");

    QString speedText(const QString &value)
    {
        return QCoreApplication::translate("Readings", "%1 rpm").arg(value);
    }

    QString radiatorText(const FanSpeeds &speeds)
    {
        // A cooler that reports one speed for the radiator answers 0 for the other two,
        // which would look like stopped fans
        const auto other = [](int speed) { return speed > 0 ? QString::number(speed) : kNone; };
        const QString first = QString::number(speeds.fan1);
        if (speeds.fan2 <= 0 && speeds.fan3 <= 0)
            return speedText(first);
        return speedText(
            QStringLiteral("%1 / %2 / %3").arg(first, other(speeds.fan2), other(speeds.fan3)));
    }

} // namespace

Readings describeReadings(const std::optional<DriverStatus> &status)
{
    Readings readings { kNone, kNone, kNone, kNone };
    if (!status)
        return readings;
    if (status->temperature)
        readings.temperature
            = QCoreApplication::translate("Readings", "%1 °C").arg(*status->temperature);
    if (status->speeds) {
        readings.pump = speedText(QString::number(status->speeds->pump));
        readings.radiator = radiatorText(*status->speeds);
        readings.waterblock = speedText(QString::number(status->speeds->waterblock));
    }
    return readings;
}

} // namespace coreliquid

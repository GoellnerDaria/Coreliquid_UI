#pragma once

// Temperature to duty curves, the data behind custom profiles. The limits here
// mirror the ones the daemon enforces in curve_check(): the daemon has the last
// word, these exist so the UI can refuse a bad curve before sending it.

#include <QString>
#include <QStringList>

#include <array>
#include <optional>

namespace coreliquid {

inline constexpr int kCurvePoints = 7;
inline constexpr int kMinimumPumpDuty = 60;
inline constexpr int kMinimumFanDuty = 20;
inline constexpr int kMaximumFullSpeedTemperature = 85;

/// The groups a custom profile sets a curve for. The radiator curve drives all
/// three radiator fans.
enum class FanGroup { Radiator, Waterblock, Pump };

struct CurvePoint {
    int temperature = 0;
    int duty = 0;

    bool operator==(const CurvePoint &) const = default;
};

using Curve = std::array<CurvePoint, kCurvePoints>;

struct FanCurves {
    Curve radiator;
    Curve waterblock;
    Curve pump;

    bool operator==(const FanCurves &) const = default;
};

int minimumDuty(FanGroup group);

/// Empty if the curve is acceptable, the user-readable reason otherwise.
QString validateCurve(const Curve &curve, FanGroup group);

/// Empty if every curve is acceptable, the first reason otherwise.
QString validateCurves(const FanCurves &curves);

/// A valid starting point for a new custom profile.
FanCurves defaultFanCurves();

/// The five CURVE commands that configure every zone, in zone order: radiator
/// fans 1 to 3, waterblock fan, pump.
QStringList curveCommands(const FanCurves &curves);

/// Storage form of a curve, "t:d,t:d,...".
QString serializeCurve(const Curve &curve);
std::optional<Curve> parseCurve(const QString &text);

} // namespace coreliquid

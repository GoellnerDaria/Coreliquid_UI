#pragma once

// Temperature to duty curves, the data behind custom profiles. The limits here
// mirror the ones the daemon enforces in curve_check(): the daemon has the last
// word, these exist so the UI can refuse a bad curve before sending it.

#include <QString>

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

    const Curve &of(FanGroup group) const;
    Curve &of(FanGroup group);

    bool operator==(const FanCurves &) const = default;
};

/// Such as "Radiator fans".
QString groupName(FanGroup group);
int minimumDuty(FanGroup group);

/// Empty if the curve is acceptable, the user-readable reason otherwise.
QString validateCurve(const Curve &curve, FanGroup group);

/// Empty if every curve is acceptable, the first reason otherwise.
QString validateCurves(const FanCurves &curves);

/// How far a point can move while the others stay where they are.
struct PointLimits {
    CurvePoint lowest;
    CurvePoint highest;

    bool operator==(const PointLimits &) const = default;
};

/// Temperatures between those of the neighbours, speeds from the group's minimum up. The
/// last point is always at full speed. In a valid curve every point has some room.
PointLimits pointLimits(const Curve &curve, int index, FanGroup group);

/// The curve with one point moved, as near to the wanted position as its limits allow. A
/// valid curve stays valid, wherever the point is moved to.
Curve movePoint(const Curve &curve, int index, CurvePoint to, FanGroup group);

/// A valid starting point for a new custom profile.
FanCurves defaultFanCurves();

/// Storage and wire form of a curve, "t:d,t:d,...".
QString serializeCurve(const Curve &curve);
std::optional<Curve> parseCurve(const QString &text);

} // namespace coreliquid

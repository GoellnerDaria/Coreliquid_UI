#pragma once

// What is known about the curves behind the cooler's own modes. The cooler doesn't report
// them, so they are approximations.

#include "core/Curve.h"
#include "core/Protocol.h"

#include <optional>

namespace coreliquid {

/// The curves of the mode as they are, only to be shown: they go below the limits for
/// custom profiles. Empty for a mode whose curves aren't known.
std::optional<FanCurves> builtinCurves(Mode mode);

/// The same as a custom profile, raised to the limits where needed. Always valid, and at no
/// temperature slower than the shown one. Empty where that is.
std::optional<FanCurves> customCurvesLike(Mode mode);

} // namespace coreliquid

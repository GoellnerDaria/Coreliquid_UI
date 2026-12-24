#pragma once

// The live readings as text, so that one that is missing never looks like a real 0.

#include "core/Protocol.h"

#include <QString>

#include <optional>

namespace coreliquid {

/// Each is "—" when there is no such reading.
struct Readings {
    QString temperature;
    QString pump;
    QString radiator; ///< One speed, or all three when the cooler reports them
    QString waterblock;
};

/// Pass nothing while the driver can't be reached: its last answer is out of date then.
Readings describeReadings(const std::optional<DriverStatus> &status);

} // namespace coreliquid

#pragma once

// The "start at login" switch: an XDG autostart entry for the current user.

#include <QString>

namespace coreliquid {

QString autostartFilePath();
bool isAutostartEnabled();

/// Returns false if the entry could not be written or removed.
bool setAutostartEnabled(bool enabled, const QString &executable);

} // namespace coreliquid

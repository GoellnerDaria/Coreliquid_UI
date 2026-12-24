#pragma once

// The tray icon while something is wrong: the app's own icon with a warning sign over it,
// so that it differs by its shape too.

#include "core/Diagnostics.h"

#include <QIcon>

namespace coreliquid {

/// For the usual tray sizes from 16 pixels on, and for light and dark panels alike: the
/// panel can have other colours than the app, and nobody says which.
QIcon trayProblemIcon(const QIcon &app, Severity severity);

} // namespace coreliquid

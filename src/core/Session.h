#pragma once

// What the app has to know about the start and the end of the desktop session.

#include <chrono>

class QEventLoop;

namespace coreliquid {

/// On Wayland, KDE closes every window when the user logs out, which looks just like the
/// user closing them. This tells the two apart. False on desktops that don't say.
bool isSessionEnding();

/// At login the app can be up before the panel. Runs the loop until there is a place for tray
/// icons, for no longer than the limit, or until something else quits the loop. A panel that
/// doesn't use D-Bus for this can't be noticed, so then it takes until the limit.
void waitForTray(QEventLoop &loop, std::chrono::milliseconds limit);

} // namespace coreliquid

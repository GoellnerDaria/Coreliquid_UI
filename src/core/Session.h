#pragma once

// Whether the desktop session is ending.

namespace coreliquid {

/// On Wayland, KDE closes every window when the user logs out, which looks just like the
/// user closing them. This tells the two apart. False on desktops that don't say.
bool isSessionEnding();

} // namespace coreliquid

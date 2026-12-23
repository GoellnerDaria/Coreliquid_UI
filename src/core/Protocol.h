#pragma once

// Constants and vocabulary of the coreliquid_driver control protocol.
// The protocol itself is documented in ../../interface.md - read it before
// touching anything in this directory.  Nothing here talks to the socket; the
// client (DriverClient) is still to be written.

#include <QString>
#include <QVector>

#include <chrono>
#include <optional>

namespace coreliquid {

/// Cooling modes accepted by the daemon (interface.md, section 5).
/// Customize (3) needs curve support, see DriverCaps::curves.
enum class Mode : int {
    Silent    = 0,
    Balance   = 1,
    Game      = 2,
    Customize = 3,  ///< Only with DriverCaps::curves, entered through a custom profile
    Default   = 4,
    Smart     = 5,
};

/// Fan and pump speeds in RPM, reported by daemons with DriverCaps::rpm.
struct FanSpeeds {
    int pump = 0;
    int fan1 = 0;
    int fan2 = 0;
    int fan3 = 0;
    int waterblock = 0;
};

/// One parsed STATUS answer.
struct DriverStatus {
    Mode mode = Mode::Smart;
    std::optional<int> temperature;  ///< Empty until the daemon's first sensor read
    std::optional<FanSpeeds> speeds;
};

/// Default control socket path. Overridden by $CORELIQUID_SOCKET.
inline constexpr auto kDefaultSocketPath = "/run/coreliquid/control.sock";
inline constexpr auto kSocketPathEnvVar  = "CORELIQUID_SOCKET";

/// Unix group that owns the socket (mode 0660, so membership is mandatory).
inline constexpr auto kControlGroup = "coreliquid";

/// systemd unit that runs the daemon.
inline constexpr auto kServiceUnit = "my_msi_driver.service";

/// One request per connection; the daemon arms a 200 ms recv timeout after
/// accept(), so the command must go out in a single write straight after
/// connect(). 2 s covers one full temperature cycle with margin.
inline constexpr std::chrono::milliseconds kRequestTimeout{2000};

/// The daemon refreshes its reading every 2 s - polling faster gains nothing.
inline constexpr std::chrono::milliseconds kPollInterval{2000};

/// Back-off between reconnect attempts while the daemon is unreachable.
inline constexpr std::chrono::milliseconds kBackoffInterval{5000};

/// Modes a UI may offer directly, in display order. Excludes Customize.
QVector<Mode> settableModes();

/// True for the firmware modes (0, 1, 2, 4, 5).
bool isSettable(Mode mode);

/// What a daemon supports. The defaults describe a daemon without CAPS.
struct DriverCaps {
    int version = 1;
    QVector<Mode> modes = settableModes();
    bool persist = false;
    bool curves = false;
    bool rpm = false;
};

/// Parses a STATUS answer permissively, so added fields don't break it.
/// Empty if the answer isn't OK or carries no valid mode.
std::optional<DriverStatus> parseStatus(const QString &answer);

/// Parses a CAPS answer. Anything but OK, as from a daemon that predates CAPS,
/// yields the version 1 defaults.
DriverCaps parseCaps(const QString &answer);

/// Human-readable name, e.g. "Silent". Unknown values render as "Mode <n>".
QString modeName(Mode mode);

/// Canonical wire form of a MODE request, e.g. "MODE 5". Callers must reject
/// non-settable modes themselves (interface.md, section 14: validate in the UI).
QString modeCommand(Mode mode);

/// Socket path in effect: $CORELIQUID_SOCKET, else kDefaultSocketPath.
QString socketPath();

}  // namespace coreliquid

#pragma once

// Constants and vocabulary of the coreliquid_driver control protocol.
// The protocol itself is documented in ../../interface.md - read it before
// touching anything in this directory.  Nothing here talks to the socket,
// that is DriverClient's job.

#include "core/Curve.h"

#include <QString>
#include <QVector>

#include <chrono>
#include <optional>

namespace coreliquid {

/// Cooling modes accepted by the daemon (interface.md, section 5).
/// Customize (3) needs curve support, see DriverCaps::curves.
enum class Mode : int {
    Silent = 0,
    Balance = 1,
    Game = 2,
    Customize = 3, ///< Only with DriverCaps::curves, entered by a PROFILE request
    Default = 4,
    Smart = 5,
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
    std::optional<int> temperature; ///< Empty while the daemon has no reading
    std::optional<FanSpeeds> speeds;
    bool coolerConnected = true; ///< Assumed when the daemon doesn't say
    bool sensorWorking = true; ///< Likewise. The cooler runs as if hot while this is false.
    QString profileId; ///< Only with Mode::Customize. Empty if the daemon gave no usable ID.
};

/// The daemon's copy of the last custom profile, from GETPROFILE.
struct StoredProfile {
    QString id;
    FanCurves curves;
};

/// Default control socket path. Overridden by $CORELIQUID_SOCKET.
inline constexpr auto kDefaultSocketPath = "/run/coreliquid/control.sock";
inline constexpr auto kSocketPathEnvVar = "CORELIQUID_SOCKET";

/// Unix group that owns the socket (mode 0660, so membership is mandatory).
inline constexpr auto kControlGroup = "coreliquid";

/// systemd unit that runs the daemon.
inline constexpr auto kServiceUnit = "my_msi_driver.service";

/// One request per connection; the daemon waits 200 ms after accept() for the
/// whole line, newline included, so the command must go out straight after
/// connect(). 2 s covers one full temperature cycle with margin.
inline constexpr std::chrono::milliseconds kRequestTimeout { 2000 };

/// The daemon refreshes its reading every 2 s - polling faster gains nothing.
inline constexpr std::chrono::milliseconds kPollInterval { 2000 };

/// Enough for the tray icon and notifications while the window can't be seen.
inline constexpr std::chrono::milliseconds kHiddenPollInterval { 10000 };

/// Back-off between reconnect attempts while the daemon is unreachable.
inline constexpr std::chrono::milliseconds kBackoffInterval { 5000 };

/// Modes a UI may offer directly, in display order. Excludes Customize.
QVector<Mode> settableModes();

/// True for the firmware modes (0, 1, 2, 4, 5).
bool isSettable(Mode mode);

/// The oldest protocol with PROFILE and with the active profile in STATUS.
inline constexpr int kRequiredProtocol = 4;

/// What a daemon supports. The defaults describe a daemon without CAPS.
struct DriverCaps {
    int version = 1;
    QVector<Mode> modes = settableModes();
    bool curves = false;
    bool rpm = false;

    bool isOutdated() const { return version < kRequiredProtocol; }
    bool operator==(const DriverCaps &) const = default;
};

/// Parses a STATUS answer permissively, so added fields don't break it.
/// Empty if the answer isn't OK or carries no valid mode.
std::optional<DriverStatus> parseStatus(const QString &answer);

/// Parses a CAPS answer. Anything but OK, as from a daemon that predates CAPS,
/// yields the version 1 defaults, and so does one without a readable version.
DriverCaps parseCaps(const QString &answer);

/// Parses a GETPROFILE answer. Empty unless the ID and all three curves are there.
std::optional<StoredProfile> parseStoredProfile(const QString &answer);

/// True for an ID the daemon takes: 1 to 36 characters from A-Z a-z 0-9 _ -
bool isValidProfileId(const QString &id);

/// Human-readable name, e.g. "Silent". Unknown values render as "Mode <n>".
QString modeName(Mode mode);

/// Canonical wire form of a MODE request, e.g. "MODE 5". Callers must reject
/// non-settable modes themselves (interface.md, section 14: validate in the UI).
QString modeCommand(Mode mode);

/// Wire form of a PROFILE request, which applies a custom profile in one go.
QString profileCommand(const QString &id, const FanCurves &curves);

/// True for a successful answer to a change that the daemon couldn't save, so
/// that it will be lost when the daemon restarts.
bool isUnsaved(const QString &answer);

/// True for the refusal of a change because the cooler is gone. Like the next one, it compares
/// one of the few reasons whose wording interface.md (section 4) guarantees.
bool isCoolerGone(const QString &answer);

/// True for the refusal of a daemon that was built without custom curves.
bool isCurvesUnsupported(const QString &answer);

/// Socket path in effect: $CORELIQUID_SOCKET, else kDefaultSocketPath.
QString socketPath();

} // namespace coreliquid

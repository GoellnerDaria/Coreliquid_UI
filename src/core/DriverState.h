#pragma once

// The live view of the daemon: polls STATUS, learns its capabilities on every
// reconnect and restart, checks that it is recent enough, and works out what to tell the user when
// it can't be reached.

#include "core/Curve.h"
#include "core/Diagnostics.h"
#include "core/DriverClient.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

namespace coreliquid {

/// The pause between two polls. Shorter in tests.
struct PollIntervals {
    std::chrono::milliseconds watched = kPollInterval;
    std::chrono::milliseconds unwatched = kHiddenPollInterval;
    std::chrono::milliseconds backoff = kBackoffInterval; ///< Watched, but there is no answer
};

/// What a failed change says about more than the change itself.
enum class FailureCause { Other, DriverLost, CoolerGone };

class DriverState : public QObject {
    Q_OBJECT

public:
    struct ChangeResult {
        QString error; ///< Empty on success, the reason on failure
        FailureCause cause = FailureCause::Other; ///< Only with an error
        bool saved = true; ///< False if the change is active but lost on a restart
    };
    using Done = std::function<void(const ChangeResult &result)>;

    /// The profile, or nothing and the reason why it couldn't be read.
    using ProfileRead
        = std::function<void(const std::optional<StoredProfile> &profile, const QString &error)>;

    explicit DriverState(
        DriverClient *client, const PollIntervals &intervals = { }, QObject *parent = nullptr);

    void start();
    void pollNow();

    /// Whether anyone can see the readings. Polls at once when that begins, and less often
    /// after it ends.
    void setWatched(bool watched);

    const DriverCaps &caps() const { return m_caps; }
    const std::optional<DriverStatus> &status() const { return m_status; }
    const HealthReport &health() const { return m_health; }

    /// The daemon answers, so status() is live. It may still be too old to use.
    bool isConnected() const
    {
        return m_health.health == Health::Healthy || m_health.health == Health::DriverOutdated;
    }
    bool isOutdated() const { return m_health.health == Health::DriverOutdated; }

    /// Empty if custom curves can be used, the user-readable reason otherwise. While the driver
    /// can't be reached, what it said last still counts, so that editing can go on.
    QString curvesUnavailableReason() const;

    /// The process that has answered last. It changes when the daemon restarts, even if that
    /// happens between two polls and nothing else shows it.
    pid_t daemonPid() const { return m_daemon; }

    void setMode(Mode mode, Done done);

    /// All or nothing: on failure the previous mode or profile stays active.
    void setProfile(const QString &id, const FanCurves &curves, Done done);

    /// Reads the daemon's own copy of the last custom profile.
    void readProfile(ProfileRead done);

public slots:
    void setUnitState(coreliquid::UnitState state);

signals:
    void statusChanged();
    void capsChanged();
    void healthChanged();
    void pollFailed();

private:
    void poll();
    void finishPoll();
    void handleCaps(const DriverReply &reply);
    void handleStatus(const DriverReply &reply);
    void handleFailure(const DriverReply &reply);
    void noteDaemon(const DriverReply &reply);
    void setHealth(Health health);
    void sendChange(const QString &command, const DriverStatus &outcome, Done done);
    QString describeError(const DriverReply &reply) const;

    Health classify(TransportError error) const;

    DriverClient *m_client;
    PollIntervals m_intervals;
    QTimer m_timer;
    pid_t m_daemon = 0;
    DriverCaps m_caps;
    bool m_capsCurrent = false; ///< Read from this daemon since it was last connected
    std::optional<DriverStatus> m_status;
    HealthReport m_health;
    TransportError m_lastError = TransportError::None;
    UnitState m_unit = UnitState::Unknown;
    bool m_started = false;
    bool m_watched = true;
    bool m_failing = false;
    bool m_pollInFlight = false; ///< Covers the CAPS request that may follow STATUS
    bool m_pollAgain = false;
};

} // namespace coreliquid

#pragma once

// The live view of the daemon: polls STATUS, learns its capabilities on every
// reconnect, and works out what to tell the user when it can't be reached.

#include "core/Curve.h"
#include "core/Diagnostics.h"
#include "core/DriverClient.h"

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

namespace coreliquid {

class DriverState : public QObject {
    Q_OBJECT

public:
    /// Called with an empty string on success, the reason on failure.
    using Done = std::function<void(const QString &error)>;

    explicit DriverState(DriverClient *client, QObject *parent = nullptr);

    void start();
    void pollNow();

    const DriverCaps &caps() const { return m_caps; }
    const std::optional<DriverStatus> &status() const { return m_status; }
    const HealthReport &health() const { return m_health; }
    bool isConnected() const { return m_health.health == Health::Healthy; }

    void setMode(Mode mode, Done done);

    /// Configures every zone, then enters Customize. Stops at the first refused
    /// curve, so the AIO never enters Customize with a half-applied set.
    void applyCurves(const FanCurves &curves, Done done);

public slots:
    void setUnitState(coreliquid::UnitState state);

signals:
    void statusChanged();
    void capsChanged();
    void healthChanged();
    /// The daemon just became reachable. status() and caps() are current.
    void reconnected();
    void pollFailed();

private:
    void poll();
    void handleStatus(const DriverReply &reply);
    void handleFailure(const DriverReply &reply);
    void setHealth(Health health);
    void schedule(std::chrono::milliseconds delay);
    void sendCurves(QStringList commands, Done done);
    QString describeError(const DriverReply &reply) const;

    DriverClient *m_client;
    QTimer m_timer;
    DriverCaps m_caps;
    std::optional<DriverStatus> m_status;
    HealthReport m_health;
    TransportError m_lastError = TransportError::None;
    UnitState m_unit = UnitState::Unknown;
    bool m_failing = false;
    bool m_pollInFlight = false;
};

} // namespace coreliquid

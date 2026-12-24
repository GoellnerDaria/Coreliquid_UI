#pragma once

// What is wrong with the cooling while the driver itself is fine. Unlike Health, several
// of these can hold at once. Also decides when a problem, or the loss of the driver, is news.

#include "core/Diagnostics.h"
#include "core/Protocol.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVector>

#include <chrono>

namespace coreliquid {

class DriverState;

/// In the order they are shown, the most urgent first.
enum class Problem {
    PumpStopped, ///< Takes several readings, so problemsIn() never has it
    CoolerDisconnected,
    SensorFailed,
};

struct ProblemReport {
    Severity severity = Severity::Critical;
    QString title;
    QString message;
};

ProblemReport describeProblem(Problem problem);

/// What a single STATUS answer shows to be wrong.
QVector<Problem> problemsIn(const DriverStatus &status);

/// True if a driver that is set up can't be reached. While something is still missing from the
/// setup, there is no driver to lose.
bool isDriverLost(Health health);

/// Shorter in tests.
struct ProblemTiming {
    /// The daemon asks the cooler once per cycle, so polls that are closer together, as after
    /// applying a profile, can show the same reading again. Less than a cycle, as timers
    /// aren't exact.
    std::chrono::milliseconds betweenReadings = kPollInterval * 3 / 4;
    /// Systemd brings a crashed daemon back in about 2 seconds, and an update takes little
    /// longer. The app can also be up before the daemon at login. Below the 10 seconds
    /// between two polls in the background, so that the second one that fails tells.
    std::chrono::milliseconds untilLost { 8000 };
};

/// Follows the problems over time, so that each occurrence is announced once.
class ProblemMonitor : public QObject {
    Q_OBJECT

public:
    explicit ProblemMonitor(
        DriverState *driver, const ProblemTiming &timing = { }, QObject *parent = nullptr);

    /// Empty while the driver can't be reached, as nothing is known then.
    const QVector<Problem> &current() const { return m_current; }

signals:
    void changed();
    /// Not emitted again for a problem that outlasts a loss of the driver.
    void occurred(coreliquid::Problem problem);
    /// Once until it answers again. DriverState::health() has the reason.
    void driverLost();

private:
    void onHealthChanged();
    void onStatus();
    void onPollFailed();
    void countPumpReading(const DriverStatus &status);
    void setCurrent(const QVector<Problem> &problems);

    DriverState *m_driver;
    ProblemTiming m_timing;
    QVector<Problem> m_current;
    QVector<Problem> m_announced; ///< Kept while it isn't known whether they still hold
    int m_stoppedReadings = 0;
    QElapsedTimer m_lastStoppedReading;
    QElapsedTimer m_unreachable; ///< Since the first failed poll
    bool m_lossAnnounced = false;
};

} // namespace coreliquid

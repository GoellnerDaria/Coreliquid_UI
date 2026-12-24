#include "core/Problems.h"

#include "core/DriverState.h"

#include <QCoreApplication>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Problems", text);
    }

    constexpr int kReadingsUntilPumpStopped = 3;

} // namespace

ProblemReport describeProblem(Problem problem)
{
    switch (problem) {
    case Problem::PumpStopped:
        return { Severity::Urgent, tr("The pump has stopped"),
            tr("Without it, the CPU can overheat even while the fans spin. Save your work and "
               "shut down the computer now. Then check the cooler and its power cables before "
               "you use the computer again.") };
    case Problem::CoolerDisconnected:
        return { Severity::Critical, tr("The cooler is not connected"),
            tr("The driver cannot reach it. Check the USB cable between the cooler and the "
               "mainboard. The driver keeps trying, and resumes the active profile once the "
               "cooler is back.") };
    case Problem::SensorFailed:
        return { Severity::Warning, tr("The CPU temperature cannot be read"),
            tr("For safety, the driver runs the cooler as if the CPU were hot, so it may be loud. "
               "It keeps trying, and returns to normal once it can read the temperature again. If "
               "this lasts, check that the kernel module coretemp (Intel) or k10temp (AMD) is "
               "loaded.") };
    }
    return { };
}

QVector<Problem> problemsIn(const DriverStatus &status)
{
    QVector<Problem> problems;
    if (!status.coolerConnected)
        problems << Problem::CoolerDisconnected;
    if (!status.sensorWorking)
        problems << Problem::SensorFailed;
    return problems;
}

bool isDriverLost(Health health)
{
    switch (health) {
    case Health::NotRunning:
    case Health::ServiceFailed:
    case Health::SocketRestricted:
    case Health::StaleSocket:
    case Health::NotResponding:
    case Health::ProtocolError:
        return true;
    case Health::Connecting:
    case Health::Healthy:
    case Health::NotInstalled:
    case Health::GroupMissing:
    case Health::NotInGroup:
    case Health::NeedsRelogin:
    case Health::DriverOutdated:
        return false;
    }
    return false;
}

ProblemMonitor::ProblemMonitor(DriverState *driver, const ProblemTiming &timing, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_timing(timing)
{
    connect(driver, &DriverState::statusChanged, this, &ProblemMonitor::onStatus);
    connect(driver, &DriverState::healthChanged, this, &ProblemMonitor::onHealthChanged);
    connect(driver, &DriverState::pollFailed, this, &ProblemMonitor::onPollFailed);
}

void ProblemMonitor::onHealthChanged()
{
    // A driver that is back says what is wrong in the status that follows
    if (m_driver->isConnected())
        return;
    m_stoppedReadings = 0;
    setCurrent({ });
}

void ProblemMonitor::onStatus()
{
    m_unreachable.invalidate();
    m_lossAnnounced = false;

    const DriverStatus status = *m_driver->status();
    countPumpReading(status);
    QVector<Problem> now = problemsIn(status);
    if (m_stoppedReadings >= kReadingsUntilPumpStopped)
        now.prepend(Problem::PumpStopped);

    const QVector<Problem> before = m_announced;
    m_announced = now;
    // Only a pump that is seen running can stop again
    const bool pumpRuns = status.speeds && status.speeds->pump > 0;
    if (before.contains(Problem::PumpStopped) && !now.contains(Problem::PumpStopped) && !pumpRuns)
        m_announced << Problem::PumpStopped;

    setCurrent(now);
    for (Problem problem : now) {
        if (!before.contains(problem))
            emit occurred(problem);
    }
}

void ProblemMonitor::onPollFailed()
{
    if (!m_unreachable.isValid())
        m_unreachable.start();
    if (m_lossAnnounced || !isDriverLost(m_driver->health().health)
        || !m_unreachable.hasExpired(m_timing.untilLost.count()))
        return;
    m_lossAnnounced = true;
    emit driverLost();
}

void ProblemMonitor::countPumpReading(const DriverStatus &status)
{
    if (!status.coolerConnected || !status.speeds || status.speeds->pump > 0) {
        m_stoppedReadings = 0;
        return;
    }
    if (m_stoppedReadings > 0 && !m_lastStoppedReading.hasExpired(m_timing.betweenReadings.count()))
        return;
    ++m_stoppedReadings;
    m_lastStoppedReading.start();
}

void ProblemMonitor::setCurrent(const QVector<Problem> &problems)
{
    if (problems == m_current)
        return;
    m_current = problems;
    emit changed();
}

} // namespace coreliquid

#include "core/Problems.h"

#include "core/DriverState.h"

#include <QCoreApplication>

#include <utility>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Problems", text);
    }

} // namespace

ProblemReport describeProblem(Problem problem)
{
    switch (problem) {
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

ProblemMonitor::ProblemMonitor(DriverState *driver, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
{
    connect(driver, &DriverState::statusChanged, this, &ProblemMonitor::update);
    connect(driver, &DriverState::healthChanged, this, &ProblemMonitor::update);
}

void ProblemMonitor::update()
{
    const bool known = m_driver->isConnected() && m_driver->status();
    const QVector<Problem> now = known ? problemsIn(*m_driver->status()) : QVector<Problem>();
    const QVector<Problem> before = known ? std::exchange(m_lastKnown, now) : m_lastKnown;

    if (now != m_current) {
        m_current = now;
        emit changed();
    }
    for (Problem problem : now) {
        if (!before.contains(problem))
            emit occurred(problem);
    }
}

} // namespace coreliquid

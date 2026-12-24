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
        return { tr("The cooler is not connected"),
            tr("The driver cannot reach it. Check the USB cable between the cooler and the "
               "mainboard. The driver keeps trying, and resumes the active profile once the "
               "cooler is back.") };
    }
    return { };
}

QVector<Problem> problemsIn(const DriverStatus &status)
{
    QVector<Problem> problems;
    if (!status.coolerConnected)
        problems << Problem::CoolerDisconnected;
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

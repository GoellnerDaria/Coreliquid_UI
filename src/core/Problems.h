#pragma once

// What is wrong with the cooling while the driver itself is fine. Unlike Health, several
// of these can hold at once.

#include "core/Diagnostics.h"
#include "core/Protocol.h"

#include <QObject>
#include <QString>
#include <QVector>

namespace coreliquid {

class DriverState;

/// In the order they are shown, the most urgent first.
enum class Problem {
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

/// Follows the problems over time, so that each occurrence is announced once.
class ProblemMonitor : public QObject {
    Q_OBJECT

public:
    explicit ProblemMonitor(DriverState *driver, QObject *parent = nullptr);

    /// Empty while the driver can't be reached, as nothing is known then.
    const QVector<Problem> &current() const { return m_current; }

signals:
    void changed();
    /// Not emitted again for a problem that outlasts a loss of the driver.
    void occurred(coreliquid::Problem problem);

private:
    void update();

    DriverState *m_driver;
    QVector<Problem> m_current;
    QVector<Problem> m_lastKnown; ///< Kept while the driver can't be reached
};

} // namespace coreliquid

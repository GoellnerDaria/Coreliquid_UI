#pragma once

// Everything wrong right now, for as long as it lasts: danger to the hardware first, then
// the driver's state, then what else is wrong with the cooling, then what came of the last
// thing the user did.

#include <QVector>
#include <QWidget>

class QVBoxLayout;

namespace coreliquid {

class DriverState;
class ErrorBanner;
class ProblemMonitor;
class ServiceControl;

class ProblemArea : public QWidget {
    Q_OBJECT

public:
    ProblemArea(DriverState *driver, ServiceControl *service, ProblemMonitor *problems,
        QWidget *parent = nullptr);

    /// Shown until the next call. An empty text removes it.
    void showNotice(const QString &text);

private:
    void refreshDriver();
    void refreshProblems();
    void updateVisibility();

    DriverState *m_driver;
    ProblemMonitor *m_problems;
    ErrorBanner *m_banner;
    ErrorBanner *m_notice;
    QVector<ErrorBanner *> m_problemBanners;
    QVBoxLayout *m_layout;
};

} // namespace coreliquid

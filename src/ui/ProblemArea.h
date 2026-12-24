#pragma once

// Everything wrong right now, for as long as it lasts: the driver's state first, then
// what is wrong with the cooling.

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

private:
    void refreshDriver();
    void refreshProblems();
    void updateVisibility();

    DriverState *m_driver;
    ProblemMonitor *m_problems;
    ErrorBanner *m_banner;
    QVector<ErrorBanner *> m_problemBanners;
    QVBoxLayout *m_layout;
};

} // namespace coreliquid

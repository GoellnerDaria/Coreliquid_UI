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

    /// What is wrong with the active profile, or with applying one. Each is shown until the
    /// next call, and an empty text means that there is nothing to say.
    void showProfileProblems(const QString &unsaved, const QString &failure);

    /// What came of anything else the user did, until the next call. An empty text removes it.
    void showNotice(const QString &text);

private:
    void refreshDriver();
    void refreshProblems();
    void showText(ErrorBanner *banner, const QString &text);
    void updateVisibility();

    DriverState *m_driver;
    ProblemMonitor *m_problems;
    ErrorBanner *m_banner;
    ErrorBanner *m_unsaved;
    ErrorBanner *m_failure;
    ErrorBanner *m_notice;
    QVector<ErrorBanner *> m_problemBanners;
    QVBoxLayout *m_layout;
};

} // namespace coreliquid

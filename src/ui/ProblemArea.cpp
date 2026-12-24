#include "ui/ProblemArea.h"

#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ServiceControl.h"
#include "ui/ErrorBanner.h"

#include <QVBoxLayout>

namespace coreliquid {

ProblemArea::ProblemArea(
    DriverState *driver, ServiceControl *service, ProblemMonitor *problems, QWidget *parent)
    : QWidget(parent)
    , m_driver(driver)
    , m_problems(problems)
    , m_banner(new ErrorBanner(this))
    , m_unsaved(new ErrorBanner(this))
    , m_failure(new ErrorBanner(this))
    , m_notice(new ErrorBanner(this))
    , m_layout(new QVBoxLayout(this))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(8);
    m_layout->addWidget(m_banner);
    for (ErrorBanner *banner : { m_unsaved, m_failure, m_notice }) {
        m_layout->addWidget(banner);
        banner->hide();
    }

    connect(driver, &DriverState::healthChanged, this, &ProblemArea::refreshDriver);
    connect(problems, &ProblemMonitor::changed, this, &ProblemArea::refreshProblems);

    connect(m_banner, &ErrorBanner::startRequested, service, &ServiceControl::start);
    connect(m_banner, &ErrorBanner::restartRequested, service, &ServiceControl::restart);
    connect(service, &ServiceControl::actionStarted, m_banner, [this] { m_banner->setBusy(true); });
    connect(
        service, &ServiceControl::actionFinished, m_banner, [this] { m_banner->setBusy(false); });

    refreshDriver();
    refreshProblems();
}

void ProblemArea::refreshDriver()
{
    m_banner->showReport(m_driver->health());
    updateVisibility();
}

void ProblemArea::refreshProblems()
{
    qDeleteAll(m_problemBanners);
    m_problemBanners.clear();
    for (Problem problem : m_problems->current()) {
        auto *banner = new ErrorBanner(this);
        banner->showProblem(problem);
        const bool urgent = describeProblem(problem).severity == Severity::Urgent;
        m_layout->insertWidget(m_layout->indexOf(urgent ? m_banner : m_unsaved), banner);
        m_problemBanners << banner;
    }
    updateVisibility();
}

void ProblemArea::showProfileProblems(const QString &unsaved, const QString &failure)
{
    showText(m_unsaved, unsaved);
    showText(m_failure, failure);
}

void ProblemArea::showNotice(const QString &text)
{
    showText(m_notice, text);
}

void ProblemArea::showText(ErrorBanner *banner, const QString &text)
{
    banner->showWarning(text);
    banner->setVisible(!text.isEmpty());
    updateVisibility();
}

void ProblemArea::updateVisibility()
{
    // An empty area would still take its share of the spacing around it
    setVisible(!m_banner->isHidden() || !m_problemBanners.isEmpty() || !m_unsaved->isHidden()
        || !m_failure->isHidden() || !m_notice->isHidden());
}

} // namespace coreliquid

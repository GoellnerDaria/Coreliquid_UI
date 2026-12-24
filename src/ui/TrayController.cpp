#include "ui/TrayController.h"

#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "ui/Outcomes.h"
#include "ui/TrayIcon.h"

#include <QActionGroup>
#include <QGuiApplication>
#include <QIcon>

namespace coreliquid {

TrayController::TrayController(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
    ProfileController *controller, ProblemMonitor *problems, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_store(store)
    , m_drafts(drafts)
    , m_controller(controller)
    , m_problems(problems)
{
    m_icon.setContextMenu(&m_menu);
    connect(&m_icon, &QSystemTrayIcon::activated, this,
        [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger)
                emit showWindowRequested();
        });

    connect(driver, &DriverState::statusChanged, this, &TrayController::onStatus);
    connect(driver, &DriverState::healthChanged, this, [this] {
        refreshIcon();
        rebuildMenu();
    });
    connect(driver, &DriverState::capsChanged, this, &TrayController::rebuildMenu);
    connect(store, &ProfileStore::changed, this, &TrayController::rebuildMenu);
    connect(drafts, &ProfileDrafts::idsChanged, this, &TrayController::rebuildMenu);
    connect(controller, &ProfileController::stateChanged, this, [this] {
        refreshIcon();
        rebuildMenu();
    });
    connect(controller, &ProfileController::applyFailed, this, &TrayController::onApplyFailed);
    connect(problems, &ProblemMonitor::changed, this, [this] {
        refreshIcon();
        rebuildMenu();
    });
    connect(problems, &ProblemMonitor::occurred, this, [this](Problem problem) {
        if (problem == Problem::CoolerDisconnected && m_toldCoolerGone)
            return;
        const ProblemReport report = describeProblem(problem);
        notify(report.title, report.message, report.severity);
    });
    connect(problems, &ProblemMonitor::driverLost, this, [this] {
        const HealthReport &report = m_driver->health();
        if (!m_toldLost)
            notify(report.title, report.message, report.severity);
    });

    rebuildMenu();
    refreshIcon();
    m_icon.show();
}

void TrayController::notify(const QString &title, const QString &message, Severity severity)
{
    constexpr int kUntilDismissed = 0;
    constexpr int kShownMs = 10000;
    if (severity == Severity::Urgent)
        m_icon.showMessage(title, message, QSystemTrayIcon::Critical, kUntilDismissed);
    else
        m_icon.showMessage(title, message, QSystemTrayIcon::Warning, kShownMs);
    emit notified(title);
}

void TrayController::onApplyFailed(
    const QString &name, const QString &reason, bool justSaved, FailureCause cause)
{
    // A profile isn't sent to a cooler known to be gone, so that was found, and told, meanwhile
    if (cause == FailureCause::CoolerGone
        && m_problems->current().contains(Problem::CoolerDisconnected))
        return;
    // The next poll finds the same thing, which must not be told twice either
    m_toldLost = m_toldLost || cause == FailureCause::DriverLost;
    m_toldCoolerGone = m_toldCoolerGone || cause == FailureCause::CoolerGone;
    notify(applyFailedTitle(name, justSaved), reason, Severity::Warning);
}

void TrayController::onStatus()
{
    m_toldLost = false;
    if (m_driver->status()->coolerConnected)
        m_toldCoolerGone = false;
    refreshIcon();
}

void TrayController::rebuildMenu()
{
    m_menu.clear();
    m_menu.addAction(tr("Show CoreLiquid"), this, &TrayController::showWindowRequested);
    m_menu.addSeparator();

    auto *group = new QActionGroup(&m_menu);
    const QVector<Profile> profiles = m_store->profiles();
    for (const Profile &profile : profiles) {
        // The changes can't be seen from here, so they aren't applied either
        QAction *action = m_menu.addAction(
            m_drafts->has(profile.id) ? tr("%1 (saved version)").arg(profile.name) : profile.name);
        action->setCheckable(true);
        action->setChecked(profile.id == m_controller->activeId());
        action->setEnabled(m_controller->cannotApplyReason(profile).isEmpty());
        group->addAction(action);
        connect(action, &QAction::triggered, this,
            [this, id = profile.id] { m_controller->apply(id); });
    }

    m_menu.addSeparator();
    m_menu.addAction(tr("Quit"), this, &TrayController::quitRequested);
}

void TrayController::refreshIcon()
{
    std::optional<Severity> severity;
    if (!m_problems->current().isEmpty())
        severity = describeProblem(m_problems->current().first()).severity;
    else if (m_driver->health().isProblem())
        severity = m_driver->health().severity;
    // Each change goes to the desktop over D-Bus, and most polls change nothing
    if (severity != m_shown || m_icon.icon().isNull()) {
        m_shown = severity;
        const QIcon app = QGuiApplication::windowIcon();
        m_icon.setIcon(severity ? trayProblemIcon(app, *severity) : app);
    }
    if (const QString text = toolTip(); text != m_icon.toolTip())
        m_icon.setToolTip(text);
}

QString TrayController::toolTip() const
{
    if (!m_problems->current().isEmpty())
        return tr("CoreLiquid: %1").arg(describeProblem(m_problems->current().first()).title);
    const std::optional<DriverStatus> &status = m_driver->status();
    if (m_driver->health().isProblem() || !m_driver->isConnected() || !status)
        return tr("CoreLiquid: %1").arg(m_driver->health().title);
    const QString name = m_controller->activeName();
    return status->temperature ? tr("CoreLiquid: %1 °C, %2").arg(*status->temperature).arg(name)
                               : tr("CoreLiquid: %1").arg(name);
}

} // namespace coreliquid

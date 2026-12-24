#include "ui/TrayController.h"

#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "ui/Outcomes.h"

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
    m_icon.setIcon(QGuiApplication::windowIcon());
    m_icon.setContextMenu(&m_menu);
    connect(&m_icon, &QSystemTrayIcon::activated, this,
        [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger)
                emit showWindowRequested();
        });

    connect(driver, &DriverState::statusChanged, this, &TrayController::refreshToolTip);
    connect(driver, &DriverState::healthChanged, this, &TrayController::onHealthChanged);
    connect(driver, &DriverState::capsChanged, this, &TrayController::rebuildMenu);
    connect(store, &ProfileStore::changed, this, &TrayController::rebuildMenu);
    connect(drafts, &ProfileDrafts::idsChanged, this, &TrayController::rebuildMenu);
    connect(controller, &ProfileController::stateChanged, this, [this] {
        refreshToolTip();
        rebuildMenu();
    });
    connect(controller, &ProfileController::applyFailed, this,
        [this](const QString &name, const QString &reason, bool justSaved) {
            notify(applyFailedTitle(name, justSaved), reason);
        });
    connect(problems, &ProblemMonitor::changed, this, [this] {
        refreshToolTip();
        rebuildMenu();
    });
    connect(problems, &ProblemMonitor::occurred, this, [this](Problem problem) {
        const ProblemReport report = describeProblem(problem);
        notify(report.title, report.message);
    });

    rebuildMenu();
    refreshToolTip();
    m_icon.show();
}

void TrayController::notify(const QString &title, const QString &message)
{
    m_icon.showMessage(title, message, QSystemTrayIcon::Warning);
    emit notified(title);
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

void TrayController::refreshToolTip()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!m_driver->isConnected() || !status) {
        m_icon.setToolTip(m_driver->health().title);
        return;
    }
    if (!m_problems->current().isEmpty()) {
        m_icon.setToolTip(
            tr("CoreLiquid: %1").arg(describeProblem(m_problems->current().first()).title));
        return;
    }
    const QString name = m_controller->activeName();
    m_icon.setToolTip(status->temperature
            ? tr("CoreLiquid: %1 °C, %2").arg(*status->temperature).arg(name)
            : tr("CoreLiquid: %1").arg(name));
}

void TrayController::onHealthChanged()
{
    refreshToolTip();
    rebuildMenu();

    const HealthReport &report = m_driver->health();
    // An old driver still cools and answers: the window says so, that is enough
    const bool isProblem = report.health != Health::Healthy && report.health != Health::Connecting
        && report.health != Health::DriverOutdated;
    if (isProblem && report.health != m_notifiedHealth)
        notify(report.title, report.message);
    m_notifiedHealth = report.health;
}

} // namespace coreliquid

#include "ui/TrayController.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>

namespace coreliquid {

TrayController::TrayController(
    DriverState *driver, ProfileStore *store, ProfileController *controller, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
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
    connect(controller, &ProfileController::stateChanged, this, [this] {
        refreshToolTip();
        rebuildMenu();
    });
    connect(controller, &ProfileController::applyFailed, this,
        [this](const QString &name, const QString &reason) {
            m_icon.showMessage(
                tr("Could not apply “%1”").arg(name), reason, QSystemTrayIcon::Warning);
        });

    rebuildMenu();
    refreshToolTip();
    m_icon.show();
}

void TrayController::rebuildMenu()
{
    m_menu.clear();
    m_menu.addAction(tr("Show CoreLiquid"), this, &TrayController::showWindowRequested);
    m_menu.addSeparator();

    auto *group = new QActionGroup(&m_menu);
    const QVector<Profile> profiles = m_store->profiles();
    for (const Profile &profile : profiles) {
        QAction *action = m_menu.addAction(profile.name);
        action->setCheckable(true);
        action->setChecked(profile.id == m_controller->activeId());
        action->setEnabled(m_controller->cannotApplyReason(profile).isEmpty());
        group->addAction(action);
        connect(action, &QAction::triggered, this,
            [this, id = profile.id] { m_controller->apply(id); });
    }

    m_menu.addSeparator();
    m_menu.addAction(tr("Quit"), qApp, &QCoreApplication::quit);
}

void TrayController::refreshToolTip()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!m_driver->isConnected() || !status) {
        m_icon.setToolTip(m_driver->health().title);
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
        m_icon.showMessage(report.title, report.message, QSystemTrayIcon::Warning);
    m_notifiedHealth = report.health;
}

} // namespace coreliquid

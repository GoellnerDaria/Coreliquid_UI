#include "ui/SettingsButton.h"

#include "core/Autostart.h"
#include "core/DriverState.h"
#include "ui/Glyph.h"

#include <QCoreApplication>
#include <QMenu>
#include <QSettings>

namespace coreliquid {

namespace {

    const auto kCloseToTrayKey = QStringLiteral("window/closeToTray");

} // namespace

SettingsButton::SettingsButton(DriverState *driver, QWidget *parent)
    : QToolButton(parent)
    , m_driver(driver)
{
    setIcon(glyphIcon(Glyph::Gear));
    setIconSize({ fontMetrics().height() + 2, fontMetrics().height() + 2 });
    setToolTip(tr("Settings"));
    setAccessibleName(tr("Settings"));
    setPopupMode(QToolButton::InstantPopup);
    setFocusPolicy(Qt::StrongFocus);

    auto *menu = new QMenu(this);
    m_closeToTray = menu->addAction(tr("Keep running in the tray"));
    m_closeToTray->setCheckable(true);
    m_closeToTray->setChecked(QSettings().value(kCloseToTrayKey, true).toBool());
    connect(m_closeToTray, &QAction::toggled, this,
        [](bool checked) { QSettings().setValue(kCloseToTrayKey, checked); });

    m_autostart = menu->addAction(tr("Start at login"));
    m_autostart->setCheckable(true);
    m_autostart->setChecked(isAutostartEnabled());
    connect(m_autostart, &QAction::toggled, this, &SettingsButton::changeAutostart);

    // Nothing happens on choosing a version, so these are only there to be read
    menu->addSeparator();
    menu->addAction(tr("CoreLiquid %1").arg(QCoreApplication::applicationVersion()))
        ->setEnabled(false);
    m_driverVersion = menu->addAction(QString());
    m_driverVersion->setEnabled(false);
    setMenu(menu);

    connect(driver, &DriverState::capsChanged, this, &SettingsButton::refreshDriverVersion);
    connect(driver, &DriverState::healthChanged, this, &SettingsButton::refreshDriverVersion);
    refreshDriverVersion();
}

bool SettingsButton::keepsRunningInTray() const
{
    return m_closeToTray->isChecked();
}

void SettingsButton::changeAutostart(bool enabled)
{
    if (setAutostartEnabled(enabled, QCoreApplication::applicationFilePath()))
        return;
    const QSignalBlocker blocker(m_autostart);
    m_autostart->setChecked(!enabled);
    emit autostartFailed(autostartFilePath());
}

void SettingsButton::refreshDriverVersion()
{
    m_driverVersion->setText(m_driver->isConnected()
            ? tr("Driver protocol %1").arg(m_driver->caps().version)
            : tr("Driver protocol —"));
}

} // namespace coreliquid

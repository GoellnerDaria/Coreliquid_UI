#include "ui/SettingsBar.h"

#include "core/Autostart.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QSettings>

namespace coreliquid {

namespace {

    const auto kCloseToTrayKey = QStringLiteral("window/closeToTray");

} // namespace

SettingsBar::SettingsBar(QWidget *parent)
    : QWidget(parent)
    , m_closeToTray(new QCheckBox(tr("Keep running in the tray when the window is closed"), this))
    , m_autostart(new QCheckBox(tr("Start at login"), this))
{
    m_closeToTray->setChecked(QSettings().value(kCloseToTrayKey, true).toBool());
    connect(m_closeToTray, &QCheckBox::toggled, this,
        [](bool checked) { QSettings().setValue(kCloseToTrayKey, checked); });

    m_autostart->setChecked(isAutostartEnabled());
    connect(m_autostart, &QCheckBox::toggled, this, &SettingsBar::changeAutostart);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_closeToTray);
    layout->addWidget(m_autostart);
    layout->addStretch();
}

bool SettingsBar::keepsRunningInTray() const
{
    return m_closeToTray->isChecked();
}

void SettingsBar::changeAutostart(bool enabled)
{
    if (setAutostartEnabled(enabled, QCoreApplication::applicationFilePath()))
        return;
    const QSignalBlocker blocker(m_autostart);
    m_autostart->setChecked(!enabled);
    emit autostartFailed(autostartFilePath());
}

} // namespace coreliquid

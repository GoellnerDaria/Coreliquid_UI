#include "ui/StatusStrip.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace coreliquid {

StatusStrip::StatusStrip(
    DriverState *driver, ProfileStore *store, ProfileController *controller, QWidget *parent)
    : QWidget(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
    , m_temperature(new QLabel(this))
    , m_active(new QLabel(this))
    , m_speeds(new QLabel(this))
{
    QFont big = m_temperature->font();
    big.setPointSizeF(big.pointSizeF() * 2.4);
    big.setBold(true);
    m_temperature->setFont(big);
    m_speeds->setWordWrap(true);

    auto *readings = new QVBoxLayout;
    readings->addWidget(m_active);
    readings->addWidget(m_speeds);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_temperature);
    layout->addSpacing(16);
    layout->addLayout(readings, 1);

    connect(driver, &DriverState::statusChanged, this, &StatusStrip::refresh);
    connect(driver, &DriverState::healthChanged, this, &StatusStrip::refresh);
    connect(controller, &ProfileController::stateChanged, this, &StatusStrip::refresh);
    refresh();
}

QString StatusStrip::activeText() const
{
    if (!m_driver->isConnected())
        return m_driver->health().title;
    if (m_controller->isApplying()) {
        const std::optional<Profile> applying = m_store->profile(m_controller->applyingId());
        return tr("Applying %1…").arg(applying ? applying->name : QString());
    }
    return tr("Active: %1").arg(m_controller->activeName());
}

void StatusStrip::refresh()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    const bool connected = m_driver->isConnected() && status.has_value();

    m_temperature->setText(
        connected && status->temperature ? tr("%1 °C").arg(*status->temperature) : tr("— °C"));
    m_active->setText(activeText());

    const bool hasSpeeds = connected && status->speeds.has_value();
    m_speeds->setVisible(hasSpeeds);
    if (hasSpeeds) {
        const FanSpeeds &speeds = *status->speeds;
        m_speeds->setText(tr("Pump %1 RPM · Radiator %2 / %3 / %4 RPM · Waterblock %5 RPM")
                .arg(speeds.pump)
                .arg(speeds.fan1)
                .arg(speeds.fan2)
                .arg(speeds.fan3)
                .arg(speeds.waterblock));
    }
}

} // namespace coreliquid

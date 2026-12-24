#include "ui/StatusStrip.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/Readings.h"
#include "ui/ElidedLabel.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace coreliquid {

namespace {

    QLabel *newCaption(const QString &text, QWidget *parent)
    {
        auto *caption = new QLabel(text, parent);
        caption->setProperty("caption", true);
        return caption;
    }

    /// Room for usual readings, so that the strip doesn't shift with every one of them.
    void reserveWidth(QLabel *label, const QString &widest)
    {
        label->ensurePolished();
        label->setMinimumWidth(label->fontMetrics().horizontalAdvance(widest));
    }

    void showReading(QLabel *label, const QString &caption, const QString &reading)
    {
        label->setText(reading);
        // On its own, a number or a dash says nothing to a screen reader
        label->setAccessibleName(QStringLiteral("%1: %2").arg(caption, reading));
    }

} // namespace

StatusStrip::StatusStrip(DriverState *driver, ProfileStore *store, ProfileController *controller,
    QWidget *settings, QWidget *parent)
    : QFrame(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
    , m_temperature(new QLabel(this))
    , m_active(new ElidedLabel(this))
{
    setProperty("tone", QStringLiteral("card"));

    QFont big = scaledFont(m_temperature->font(), 2.6);
    big.setBold(true);
    m_temperature->setFont(big);
    reserveWidth(m_temperature, QStringLiteral("88 °C"));
    auto *cpu = new QVBoxLayout;
    cpu->setSpacing(0);
    cpu->addWidget(m_temperature);
    cpu->addWidget(newCaption(tr("CPU"), this));

    auto *speeds = new QHBoxLayout;
    speeds->setSpacing(32);
    m_pump = addSpeed(speeds, tr("Pump"));
    m_radiator = addSpeed(speeds, tr("Radiator fans"));
    m_waterblock = addSpeed(speeds, tr("Waterblock"));
    speeds->addStretch(1);
    auto *middle = new QVBoxLayout;
    middle->setSpacing(10);
    middle->addLayout(speeds);
    middle->addWidget(m_active);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(18, 14, 14, 14);
    layout->setSpacing(32);
    layout->addLayout(cpu);
    layout->addLayout(middle, 1);
    layout->addWidget(settings, 0, Qt::AlignTop);

    connect(driver, &DriverState::statusChanged, this, &StatusStrip::refresh);
    connect(driver, &DriverState::healthChanged, this, &StatusStrip::refresh);
    connect(controller, &ProfileController::stateChanged, this, &StatusStrip::refresh);
    refresh();
}

QLabel *StatusStrip::addSpeed(QHBoxLayout *speeds, const QString &caption)
{
    auto *value = new QLabel(this);
    QFont font = scaledFont(value->font(), 1.15);
    font.setWeight(QFont::DemiBold);
    value->setFont(font);
    reserveWidth(value, QStringLiteral("8888 rpm"));

    auto *column = new QVBoxLayout;
    column->setSpacing(2);
    column->addWidget(newCaption(caption, this));
    column->addWidget(value);
    speeds->addLayout(column);
    return value;
}

QString StatusStrip::activeText() const
{
    if (m_driver->health().health == Health::Connecting)
        return m_driver->health().title;
    if (!m_driver->isConnected())
        return tr("Active: —");
    if (m_controller->isApplying()) {
        const std::optional<Profile> applying = m_store->profile(m_controller->applyingId());
        return tr("Applying %1…").arg(applying ? applying->name : QString());
    }
    return tr("Active: %1").arg(m_controller->activeName());
}

void StatusStrip::refresh()
{
    const Readings readings
        = describeReadings(m_driver->isConnected() ? m_driver->status() : std::nullopt);
    showReading(m_temperature, tr("CPU temperature"), readings.temperature);
    showReading(m_pump, tr("Pump"), readings.pump);
    showReading(m_radiator, tr("Radiator fans"), readings.radiator);
    showReading(m_waterblock, tr("Waterblock"), readings.waterblock);
    m_active->setText(activeText());
}

} // namespace coreliquid

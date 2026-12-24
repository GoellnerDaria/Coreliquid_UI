#include "core/ProfileController.h"

#include <algorithm>

namespace coreliquid {

ProfileController::ProfileController(DriverState *driver, ProfileStore *store, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_store(store)
{
    connect(driver, &DriverState::healthChanged, this, &ProfileController::onHealthChanged);
    connect(driver, &DriverState::statusChanged, this, &ProfileController::onStatus);
    connect(store, &ProfileStore::changed, this, &ProfileController::publish);
}

QString ProfileController::cannotApplyReason(const Profile &profile) const
{
    if (!m_driver->isConnected())
        return tr("The driver is not reachable.");
    if (m_driver->isOutdated())
        return tr("Please update the driver to switch profiles.");
    if (m_driver->status() && !m_driver->status()->coolerConnected)
        return tr("The cooler is not connected.");
    if (isApplying())
        return tr("Another profile is being applied.");
    if (profile.isCustom() && !m_driver->caps().curves)
        return tr("The installed driver does not support custom fan curves.");
    if (profile.isCustom())
        return validateCurves(*profile.curves);
    return { };
}

void ProfileController::apply(const QString &id)
{
    const std::optional<Profile> profile = m_store->profile(id);
    if (!profile)
        return;
    const QString reason = cannotApplyReason(*profile);
    if (!reason.isEmpty()) {
        emit applyFailed(profile->name, reason);
        return;
    }

    m_applyingId = id;
    publish();

    auto done = [this, profile = *profile](const DriverState::ChangeResult &result) {
        m_applyingId.clear();
        if (result.error.isEmpty()) {
            if (profile.isCustom())
                m_running = StoredProfile { profile.id, *profile.curves };
            if (!result.saved)
                emit notSavedByDriver(profile.name);
        }
        else {
            emit applyFailed(profile.name, result.error);
        }
        publish();
    };
    if (profile->isCustom())
        m_driver->setProfile(id, *profile->curves, done);
    else
        m_driver->setMode(profile->mode, done);
}

QString ProfileController::activeId() const
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!m_driver->isConnected() || !status)
        return { };
    return status->mode == Mode::Customize ? status->profileId : builtinProfileId(status->mode);
}

QString ProfileController::activeName() const
{
    if (isActiveUnknown())
        return tr("Unknown custom profile");
    const std::optional<Profile> active = m_store->profile(activeId());
    return active ? active->name : QString();
}

bool ProfileController::isActiveUnknown() const
{
    const std::optional<DriverStatus> &status = m_driver->status();
    return m_driver->isConnected() && status && status->mode == Mode::Customize
        && !m_store->profile(status->profileId);
}

bool ProfileController::curvesDiffer() const
{
    const QString id = activeId();
    if (!m_running || m_running->id != id)
        return false;
    const std::optional<Profile> saved = m_store->profile(id);
    return saved && saved->isCustom() && *saved->curves != m_running->curves;
}

bool ProfileController::canAddActive() const
{
    return isActiveUnknown() && !m_driver->isOutdated() && !m_adding;
}

void ProfileController::addActive()
{
    if (!canAddActive())
        return;
    const QString id = activeId();
    if (id.isEmpty()) {
        emit addFailed(tr("The driver gives this profile no usable ID."));
        return;
    }

    m_adding = true;
    publish();
    m_driver->readProfile(
        [this, id](const std::optional<StoredProfile> &running, const QString &error) {
            m_adding = false;
            const QString reason = running ? saveActive(id, *running) : error;
            publish();
            if (reason.isEmpty()) {
                emit activeAdded(id);
                return;
            }
            emit addFailed(reason);
            m_driver->pollNow();
        });
}

QString ProfileController::saveActive(const QString &id, const StoredProfile &running)
{
    if (running.id != id)
        return tr("The active profile has changed in the meantime.");
    const QString problem = validateCurves(running.curves);
    if (!problem.isEmpty())
        return problem;
    m_running = running;
    return m_store->add(id, unusedName(), running.curves)
        ? QString()
        : tr("It could not be added to your profiles.");
}

QString ProfileController::unusedName() const
{
    const QVector<Profile> profiles = m_store->profiles();
    const QString base = tr("Custom profile");
    QString name = base;
    for (int number = 2; std::any_of(profiles.begin(), profiles.end(),
             [&name](const Profile &profile) { return profile.name == name; });
        ++number)
        name = QStringLiteral("%1 %2").arg(base).arg(number);
    return name;
}

void ProfileController::onHealthChanged()
{
    // Whatever comes back may run something else
    if (!m_driver->isConnected())
        m_running.reset();
    publish();
}

void ProfileController::onStatus()
{
    publish();

    // STATUS can't show that the same ID was applied with other curves, so the curves
    // are read along with every one that names a saved profile
    const std::optional<Profile> active = m_store->profile(activeId());
    if (m_reading || m_driver->isOutdated() || !active || !active->isCustom())
        return;
    m_reading = true;
    m_driver->readProfile([this](const std::optional<StoredProfile> &running, const QString &) {
        m_reading = false;
        m_running = running;
        publish();
    });
}

void ProfileController::publish()
{
    State state { m_applyingId, activeId(), activeName(), isActiveUnknown(), canAddActive(),
        curvesDiffer() };
    if (state == m_published)
        return;
    m_published = std::move(state);
    emit stateChanged();
}

} // namespace coreliquid

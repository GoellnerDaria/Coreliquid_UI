#include "core/ProfileController.h"

#include <algorithm>

namespace coreliquid {

ProfileController::ProfileController(
    DriverState *driver, ProfileStore *store, ProfileDrafts *drafts, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_store(store)
    , m_drafts(drafts)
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
    if (const std::optional<Profile> profile = m_store->profile(id))
        startApplying(*profile, false);
}

void ProfileController::saveAndApply(const QString &id)
{
    const std::optional<Profile> before = m_store->profile(id);
    if (!before)
        return;
    const bool hasDraft = m_drafts->has(id);
    if (hasDraft && cannotApplyReason(*before).isEmpty() && !m_drafts->save(id))
        return;
    startApplying(*m_store->profile(id), hasDraft && !m_drafts->has(id));
}

bool ProfileController::save(const QString &id)
{
    if (!m_drafts->has(id))
        return true;
    if (!m_drafts->save(id))
        return false;
    // What is being applied decides what is active, so that has to end first
    if (isApplying())
        m_savedMeanwhile << id;
    else if (id == lastActiveId())
        startApplying(*m_store->profile(id), true);
    return true;
}

bool ProfileController::saveAll()
{
    const QStringList ids = m_drafts->ids();
    return std::all_of(ids.begin(), ids.end(), [this](const QString &id) { return save(id); });
}

void ProfileController::startApplying(const Profile &profile, bool justSaved)
{
    const QString reason = cannotApplyReason(profile);
    if (!reason.isEmpty()) {
        emit applyFailed(profile.name, reason, justSaved,
            m_driver->isConnected() ? FailureCause::Other : FailureCause::DriverLost);
        return;
    }

    m_applyingId = profile.id;
    publish();

    auto done = [this, profile, justSaved](const DriverState::ChangeResult &result) {
        finishApplying(profile, justSaved, result);
    };
    if (profile.isCustom())
        m_driver->setProfile(profile.id, *profile.curves, done);
    else
        m_driver->setMode(profile.mode, done);
}

void ProfileController::finishApplying(
    const Profile &profile, bool justSaved, const DriverState::ChangeResult &result)
{
    m_applyingId.clear();
    if (result.error.isEmpty()) {
        if (profile.isCustom())
            m_running = StoredProfile { profile.id, *profile.curves };
        m_known = running();
        if (!result.saved)
            emit notSavedByDriver(profile.name);
    }
    else {
        // Without an answer, it may have been carried out all the same
        if (result.cause == FailureCause::DriverLost)
            m_known.reset();
        emit applyFailed(profile.name, result.error, justSaved, result.cause);
    }

    const bool savedMeanwhile = m_savedMeanwhile.contains(lastActiveId());
    m_savedMeanwhile.clear();
    if (const std::optional<Profile> active = m_store->profile(lastActiveId());
        savedMeanwhile && active)
        startApplying(*active, true);
    publish();
}

QString ProfileController::lastActiveId() const
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!status)
        return { };
    return status->mode == Mode::Customize ? status->profileId : builtinProfileId(status->mode);
}

QString ProfileController::activeId() const
{
    return m_driver->isConnected() ? lastActiveId() : QString();
}

bool ProfileController::canDelete(const QString &id) const
{
    const std::optional<Profile> profile = m_store->profile(id);
    return profile && profile->isCustom() && id != lastActiveId() && id != m_applyingId;
}

QString ProfileController::activeName() const
{
    if (isActiveUnknown())
        return tr("Unknown custom profile");
    return nameOf(activeId());
}

QString ProfileController::nameOf(const QString &id) const
{
    const std::optional<Profile> profile = m_store->profile(id);
    return profile ? profile->name : QString();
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
    if (!m_driver->isConnected()) {
        m_running.reset();
        m_known.reset();
    }
    publish();
}

void ProfileController::onStatus()
{
    compareCurves();
    publish();
}

/// On connecting, and whenever something else than this app may have changed them. STATUS
/// doesn't show it when the active ID is applied again with other curves, which then goes
/// unnoticed until the next connection: asking along with every poll isn't worth it.
void ProfileController::compareCurves()
{
    if (m_reading || m_known == running())
        return;
    if (m_running && m_running->id != lastActiveId())
        m_running.reset();
    m_known = running();
    const std::optional<Profile> active = m_store->profile(activeId());
    if (m_driver->isOutdated() || !active || !active->isCustom())
        return;
    m_reading = true;
    m_driver->readProfile([this](const std::optional<StoredProfile> &running, const QString &) {
        m_reading = false;
        m_running = running;
        if (!running)
            m_known.reset(); // The next poll tries again
        publish();
    });
}

void ProfileController::publish()
{
    State state { m_applyingId, activeId(), activeName(), isActiveUnknown(), canAddActive(),
        curvesDiffer(), lastActiveId() };
    if (state == m_published)
        return;
    m_published = std::move(state);
    emit stateChanged();
}

} // namespace coreliquid

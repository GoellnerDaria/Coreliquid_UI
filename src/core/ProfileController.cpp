#include "core/ProfileController.h"

namespace coreliquid {

ProfileController::ProfileController(DriverState *driver, ProfileStore *store, QObject *parent)
    : QObject(parent)
    , m_driver(driver)
    , m_store(store)
{
    connect(driver, &DriverState::reconnected, this, &ProfileController::onReconnected);
    connect(driver, &DriverState::statusChanged, this, &ProfileController::onStatus);
}

QString ProfileController::cannotApplyReason(const Profile &profile) const
{
    if (!m_driver->isConnected())
        return tr("The driver is not reachable.");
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
    emit stateChanged();

    auto done = [this, id, name = profile->name](const DriverState::ChangeResult &result) {
        m_applyingId.clear();
        if (result.error.isEmpty()) {
            m_changedExternally = false;
            m_store->setActiveId(id);
            if (!result.saved)
                emit notSavedByDriver(name);
        }
        else {
            emit applyFailed(name, result.error);
        }
        emit stateChanged();
    };
    if (profile->isCustom())
        m_driver->setProfile(id, *profile->curves, done);
    else
        m_driver->setMode(profile->mode, done);
}

void ProfileController::adopt(Mode mode, bool external)
{
    m_store->setActiveId(isSettable(mode) ? builtinProfileId(mode) : QString());
    if (m_changedExternally != external) {
        m_changedExternally = external;
        emit stateChanged();
    }
}

void ProfileController::onReconnected()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!status)
        return;

    const std::optional<Profile> desired = m_store->profile(m_store->activeId());
    if (!desired) {
        adopt(status->mode, false);
    }
    else if (desired->mode != status->mode) {
        // A daemon that forgets its mode needs it back; one that persists it
        // knows better than our last saved choice
        if (m_driver->caps().persist)
            adopt(status->mode, false);
        else
            apply(desired->id);
    }
    emit stateChanged();
}

void ProfileController::onStatus()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    if (!status || isApplying())
        return;

    const std::optional<Profile> active = m_store->profile(m_store->activeId());
    if (!active)
        adopt(status->mode, false);
    else if (active->mode != status->mode)
        adopt(status->mode, true);
}

} // namespace coreliquid

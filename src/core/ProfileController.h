#pragma once

// Ties saved profiles to the daemon: applies them, and keeps "which profile is
// active" honest. The daemon is authoritative about the mode.

#include "core/DriverState.h"
#include "core/ProfileStore.h"

#include <QObject>

namespace coreliquid {

class ProfileController : public QObject {
    Q_OBJECT

public:
    ProfileController(DriverState *driver, ProfileStore *store, QObject *parent = nullptr);

    void apply(const QString &id);

    /// Empty if the profile can be applied now, the user-readable reason otherwise.
    QString cannotApplyReason(const Profile &profile) const;

    bool isApplying() const { return !m_applyingId.isEmpty(); }
    QString applyingId() const { return m_applyingId; }

    /// The mode was last changed by something other than this app.
    bool changedExternally() const { return m_changedExternally; }

signals:
    void stateChanged();
    void applyFailed(const QString &profileName, const QString &reason);
    /// The profile is active, but the driver will forget it when it restarts.
    void notSavedByDriver(const QString &profileName);

private:
    void onReconnected();
    void onStatus();
    void adopt(Mode mode, bool external);

    DriverState *m_driver;
    ProfileStore *m_store;
    QString m_applyingId;
    bool m_changedExternally = false;
};

} // namespace coreliquid

#pragma once

// Ties saved profiles to the daemon. The daemon alone decides what is active:
// this translates what it reports into the user's profiles, and changes the
// cooling only when the user asks for it.

#include "core/DriverState.h"
#include "core/ProfileStore.h"

#include <QObject>

#include <optional>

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

    /// The profile the daemon reports as active, whether or not it is in the library.
    /// Empty while the daemon isn't reachable, or if it gives a custom profile no usable ID.
    QString activeId() const;

    /// What to call it. Empty while the daemon isn't reachable.
    QString activeName() const;

    /// A custom profile is active that isn't in the library.
    bool isActiveUnknown() const;

    /// Saves the unknown active profile in the library, under the ID it already has.
    /// Ends in activeAdded or addFailed.
    void addActive();
    bool canAddActive() const;

    /// The daemon runs the active profile with other curves than the saved ones.
    bool curvesDiffer() const;

signals:
    /// Anything above has changed.
    void stateChanged();
    void applyFailed(const QString &profileName, const QString &reason);
    /// The profile is active, but the driver will forget it when it restarts.
    void notSavedByDriver(const QString &profileName);
    void activeAdded(const QString &id);
    void addFailed(const QString &reason);

private:
    /// Everything stateChanged stands for, to emit it only when something did change.
    struct State {
        QString applyingId;
        QString activeId;
        QString activeName;
        bool unknown = false;
        bool canAdd = false;
        bool differ = false;

        bool operator==(const State &) const = default;
    };

    void onHealthChanged();
    void onStatus();
    void publish();
    QString unusedName() const;
    /// Returns why that failed, or nothing.
    QString saveActive(const QString &id, const StoredProfile &running);

    DriverState *m_driver;
    ProfileStore *m_store;
    QString m_applyingId;
    std::optional<StoredProfile> m_running; ///< As last read. Empty if that isn't known.
    State m_published;
    bool m_reading = false;
    bool m_adding = false;
};

} // namespace coreliquid

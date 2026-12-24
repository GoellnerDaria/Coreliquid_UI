#pragma once

// Ties saved profiles to the daemon. The daemon alone decides what is active:
// this translates what it reports into the user's profiles, and changes the
// cooling only when the user asks for it.

#include "core/DriverState.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"

#include <QObject>
#include <QStringList>

#include <optional>

namespace coreliquid {

class ProfileController : public QObject {
    Q_OBJECT

public:
    ProfileController(
        DriverState *driver, ProfileStore *store, ProfileDrafts *drafts, QObject *parent = nullptr);

    /// Applies the saved version. A draft stays as it is.
    void apply(const QString &id);

    /// Applies what the user is looking at: a draft is saved first. If the profile can't be
    /// applied to begin with, or not be saved, nothing happens.
    void saveAndApply(const QString &id);

    /// Saves the draft, and applies it too if the profile is active. False if it couldn't be
    /// written, which leaves everything as it was. Without a draft there is nothing to do.
    bool save(const QString &id);

    /// Like save(), for every draft. Stops at the first that can't be written.
    bool saveAll();

    /// Empty if the profile can be applied now, the user-readable reason otherwise.
    QString cannotApplyReason(const Profile &profile) const;

    bool isApplying() const { return !m_applyingId.isEmpty(); }
    QString applyingId() const { return m_applyingId; }

    /// The profile the daemon reports as active, whether or not it is in the library.
    /// Empty while the daemon isn't reachable, or if it gives a custom profile no usable ID.
    QString activeId() const;

    /// A custom profile that isn't active, nor was when the driver was last heard of.
    bool canDelete(const QString &id) const;

    /// Empty if it isn't in the library.
    QString nameOf(const QString &id) const;

    /// What to call the active one. Empty while the daemon isn't reachable.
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
    /// With justSaved, a draft was saved for this, and only running it didn't work.
    void applyFailed(const QString &profileName, const QString &reason, bool justSaved,
        coreliquid::FailureCause cause);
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
        QString lastActiveId;

        bool operator==(const State &) const = default;
    };

    /// Whose curves are running, as far as polls can tell. While this stays the same, they
    /// aren't read again.
    struct Running {
        pid_t daemon = 0;
        QString id;

        bool operator==(const Running &) const = default;
    };

    void startApplying(const Profile &profile, bool justSaved);
    void finishApplying(const Profile &profile, bool justSaved, const DriverState::ChangeResult &);
    /// Also while the driver can't be reached.
    QString lastActiveId() const;
    void onHealthChanged();
    void onStatus();
    void compareCurves();
    Running running() const { return { m_driver->daemonPid(), lastActiveId() }; }
    void publish();
    QString unusedName() const;
    /// Returns why that failed, or nothing.
    QString saveActive(const QString &id, const StoredProfile &running);

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    QString m_applyingId;
    QStringList m_savedMeanwhile; ///< Saved while something was being applied
    std::optional<StoredProfile> m_running; ///< As last read. Empty if that isn't known.
    std::optional<Running> m_known; ///< What m_running was last brought up to date for
    State m_published;
    bool m_reading = false;
    bool m_adding = false;
};

} // namespace coreliquid

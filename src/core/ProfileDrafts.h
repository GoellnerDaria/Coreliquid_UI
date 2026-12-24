#pragma once

// Changes to the curves of custom profiles that aren't saved yet. They exist only here,
// in memory: nothing is written or sent while the user is editing.

#include "core/ProfileStore.h"

#include <QHash>
#include <QObject>
#include <QStringList>

#include <optional>

namespace coreliquid {

class ProfileDrafts : public QObject {
    Q_OBJECT

public:
    explicit ProfileDrafts(ProfileStore *store, QObject *parent = nullptr);

    bool has(const QString &id) const { return m_drafts.contains(id); }

    /// The profiles with a draft, in the order of the store.
    QStringList ids() const;

    /// What the user is working on: the draft, or the saved curves without one. Empty if it
    /// isn't a custom profile.
    std::optional<FanCurves> curves(const QString &id) const;

    /// Ignored for invalid curves and for profiles that aren't custom. Curves like the
    /// saved ones are no draft.
    void edit(const QString &id, const FanCurves &curves);

    void discard(const QString &id);

    /// Without a draft there is nothing to do. The draft is kept if it can't be written.
    bool save(const QString &id);

    /// Copies what curves() returns, so a draft ends up in the copy and also stays where
    /// it is. A built-in mode with known curves gives customCurvesLike(). Returns the ID of
    /// the copy, empty if there is none.
    QString duplicate(const QString &id, const QString &name);

signals:
    /// Any draft is different now, or gone.
    void changed();
    /// There are drafts of other profiles than before. Comes before changed().
    void idsChanged();

private:
    void dropOutdated();

    ProfileStore *m_store;
    QHash<QString, FanCurves> m_drafts;
};

} // namespace coreliquid

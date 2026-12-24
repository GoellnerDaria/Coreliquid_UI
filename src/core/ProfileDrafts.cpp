#include "core/ProfileDrafts.h"

#include "core/BuiltinCurves.h"

namespace coreliquid {

ProfileDrafts::ProfileDrafts(ProfileStore *store, QObject *parent)
    : QObject(parent)
    , m_store(store)
{
    connect(store, &ProfileStore::changed, this, &ProfileDrafts::dropOutdated);
}

QStringList ProfileDrafts::ids() const
{
    QStringList ids;
    const QVector<Profile> profiles = m_store->profiles();
    for (const Profile &profile : profiles) {
        if (has(profile.id))
            ids << profile.id;
    }
    return ids;
}

std::optional<FanCurves> ProfileDrafts::curves(const QString &id) const
{
    const auto draft = m_drafts.constFind(id);
    if (draft != m_drafts.constEnd())
        return *draft;
    const std::optional<Profile> saved = m_store->profile(id);
    return saved ? saved->curves : std::nullopt;
}

void ProfileDrafts::edit(const QString &id, const FanCurves &curves)
{
    const std::optional<Profile> saved = m_store->profile(id);
    if (!saved || !saved->isCustom() || !validateCurves(curves).isEmpty())
        return;
    if (curves == *saved->curves) {
        discard(id);
        return;
    }
    const bool isNew = !has(id);
    if (!isNew && m_drafts.value(id) == curves)
        return;
    m_drafts.insert(id, curves);
    if (isNew)
        emit idsChanged();
    emit changed();
}

void ProfileDrafts::discard(const QString &id)
{
    if (m_drafts.remove(id) == 0)
        return;
    emit idsChanged();
    emit changed();
}

bool ProfileDrafts::save(const QString &id)
{
    // Once stored it is like the saved version, and dropOutdated() removes it
    return !has(id) || m_store->updateCurves(id, m_drafts.value(id));
}

QString ProfileDrafts::duplicate(const QString &id, const QString &name)
{
    const std::optional<Profile> original = m_store->profile(id);
    if (!original)
        return { };
    const std::optional<FanCurves> copied
        = original->isCustom() ? curves(id) : customCurvesLike(original->mode);
    return copied ? m_store->create(name, *copied) : QString();
}

void ProfileDrafts::dropOutdated()
{
    const auto dropped = m_drafts.removeIf([this](const auto &draft) {
        const std::optional<Profile> saved = m_store->profile(draft.key());
        return !saved || saved->curves == draft.value();
    });
    if (dropped == 0)
        return;
    emit idsChanged();
    emit changed();
}

} // namespace coreliquid

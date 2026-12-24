#include "core/ProfileStore.h"

#include <QUuid>

namespace coreliquid {

namespace {

    const auto kProfilesKey = QStringLiteral("profiles");
    constexpr int kLongestQuotedName = 32;

} // namespace

QString builtinProfileId(Mode mode)
{
    return QStringLiteral("builtin:%1").arg(static_cast<int>(mode));
}

QString quotedName(const QString &name)
{
    const QString shown = name.size() > kLongestQuotedName
        ? name.first(kLongestQuotedName - 1).trimmed() + QStringLiteral("…")
        : name;
    return QStringLiteral("“%1”").arg(shown);
}

ProfileStore::ProfileStore(const QString &settingsFile, QObject *parent)
    : QObject(parent)
    , m_settings(settingsFile.isEmpty() ? QSettings().fileName() : settingsFile,
          settingsFile.isEmpty() ? QSettings().format() : QSettings::IniFormat)
{
    load();
}

void ProfileStore::load()
{
    m_custom.clear();
    const int count = m_settings.beginReadArray(kProfilesKey);
    for (int i = 0; i < count; ++i) {
        m_settings.setArrayIndex(i);
        const std::optional<Curve> radiator
            = parseCurve(m_settings.value(QStringLiteral("radiator")).toString());
        const std::optional<Curve> waterblock
            = parseCurve(m_settings.value(QStringLiteral("waterblock")).toString());
        const std::optional<Curve> pump
            = parseCurve(m_settings.value(QStringLiteral("pump")).toString());
        // A hand-edited or damaged entry must never reach the cooler
        if (!radiator || !waterblock || !pump)
            continue;
        const FanCurves curves { *radiator, *waterblock, *pump };
        if (!validateCurves(curves).isEmpty())
            continue;

        Profile profile;
        profile.id = m_settings.value(QStringLiteral("id")).toString();
        profile.name = m_settings.value(QStringLiteral("name")).toString();
        profile.mode = Mode::Customize;
        profile.curves = curves;
        if (isUsableId(profile.id))
            m_custom.append(profile);
    }
    m_settings.endArray();
}

void ProfileStore::save()
{
    m_settings.remove(kProfilesKey);
    m_settings.beginWriteArray(kProfilesKey, m_custom.size());
    for (int i = 0; i < m_custom.size(); ++i) {
        const Profile &profile = m_custom[i];
        m_settings.setArrayIndex(i);
        m_settings.setValue(QStringLiteral("id"), profile.id);
        m_settings.setValue(QStringLiteral("name"), profile.name);
        m_settings.setValue(QStringLiteral("radiator"), serializeCurve(profile.curves->radiator));
        m_settings.setValue(
            QStringLiteral("waterblock"), serializeCurve(profile.curves->waterblock));
        m_settings.setValue(QStringLiteral("pump"), serializeCurve(profile.curves->pump));
    }
    m_settings.endArray();
    m_settings.sync();
    emit changed();
}

QVector<Profile> ProfileStore::profiles() const
{
    QVector<Profile> all;
    for (Mode mode : settableModes())
        all.append(Profile { builtinProfileId(mode), modeName(mode), mode, std::nullopt });
    all.append(m_custom);
    return all;
}

std::optional<Profile> ProfileStore::profile(const QString &id) const
{
    const QVector<Profile> all = profiles();
    for (const Profile &candidate : all) {
        if (candidate.id == id)
            return candidate;
    }
    return std::nullopt;
}

bool ProfileStore::isUsableId(const QString &id) const
{
    return isValidProfileId(id) && customIndex(id) < 0;
}

int ProfileStore::customIndex(const QString &id) const
{
    for (int i = 0; i < m_custom.size(); ++i) {
        if (m_custom[i].id == id)
            return i;
    }
    return -1;
}

QString ProfileStore::create(const QString &name, const FanCurves &curves)
{
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return add(id, name, curves) ? id : QString();
}

bool ProfileStore::add(const QString &id, const QString &name, const FanCurves &curves)
{
    if (!isUsableId(id) || name.trimmed().isEmpty() || !validateCurves(curves).isEmpty())
        return false;
    m_custom.append(Profile { id, name.trimmed(), Mode::Customize, curves });
    save();
    return true;
}

QString ProfileStore::duplicate(const QString &id, const QString &name)
{
    const int index = customIndex(id);
    return index < 0 ? QString() : create(name, *m_custom[index].curves);
}

bool ProfileStore::rename(const QString &id, const QString &name)
{
    const int index = customIndex(id);
    if (index < 0 || name.trimmed().isEmpty())
        return false;
    m_custom[index].name = name.trimmed();
    save();
    return true;
}

bool ProfileStore::updateCurves(const QString &id, const FanCurves &curves)
{
    const int index = customIndex(id);
    if (index < 0 || !validateCurves(curves).isEmpty())
        return false;
    m_custom[index].curves = curves;
    save();
    return true;
}

bool ProfileStore::remove(const QString &id)
{
    const int index = customIndex(id);
    if (index < 0)
        return false;
    m_custom.removeAt(index);
    save();
    return true;
}

} // namespace coreliquid

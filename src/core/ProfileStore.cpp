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
    , m_file(settingsFile.isEmpty() ? QSettings().fileName() : settingsFile)
    , m_format(settingsFile.isEmpty() ? QSettings().format() : QSettings::IniFormat)
{
    load();
}

void ProfileStore::load()
{
    QSettings settings(m_file, m_format);
    const int count = settings.beginReadArray(kProfilesKey);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const std::optional<Curve> radiator
            = parseCurve(settings.value(QStringLiteral("radiator")).toString());
        const std::optional<Curve> waterblock
            = parseCurve(settings.value(QStringLiteral("waterblock")).toString());
        const std::optional<Curve> pump
            = parseCurve(settings.value(QStringLiteral("pump")).toString());
        // A hand-edited or damaged entry must never reach the cooler
        if (!radiator || !waterblock || !pump)
            continue;
        const FanCurves curves { *radiator, *waterblock, *pump };
        if (!validateCurves(curves).isEmpty())
            continue;

        Profile profile;
        profile.id = settings.value(QStringLiteral("id")).toString();
        profile.name = settings.value(QStringLiteral("name")).toString();
        profile.mode = Mode::Customize;
        profile.curves = curves;
        if (isUsableId(profile.id))
            m_custom.append(profile);
    }
    settings.endArray();
}

bool ProfileStore::replaceWith(const QVector<Profile> &custom)
{
    if (!write(custom)) {
        // QSettings keeps what it couldn't write, and would add it to the file with the
        // next change of any setting
        write(m_custom);
        emit writeFailed(m_file);
        return false;
    }
    m_custom = custom;
    emit changed();
    return true;
}

bool ProfileStore::write(const QVector<Profile> &custom) const
{
    // A new one each time, because an error sticks to the object
    QSettings settings(m_file, m_format);
    settings.remove(kProfilesKey);
    settings.beginWriteArray(kProfilesKey, custom.size());
    for (int i = 0; i < custom.size(); ++i) {
        const Profile &profile = custom[i];
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("id"), profile.id);
        settings.setValue(QStringLiteral("name"), profile.name);
        settings.setValue(QStringLiteral("radiator"), serializeCurve(profile.curves->radiator));
        settings.setValue(QStringLiteral("waterblock"), serializeCurve(profile.curves->waterblock));
        settings.setValue(QStringLiteral("pump"), serializeCurve(profile.curves->pump));
    }
    settings.endArray();
    settings.sync();
    return settings.status() == QSettings::NoError;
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
    QVector<Profile> custom = m_custom;
    custom.append(Profile { id, name.trimmed(), Mode::Customize, curves });
    return replaceWith(custom);
}

bool ProfileStore::rename(const QString &id, const QString &name)
{
    const int index = customIndex(id);
    if (index < 0 || name.trimmed().isEmpty())
        return false;
    QVector<Profile> custom = m_custom;
    custom[index].name = name.trimmed();
    return replaceWith(custom);
}

bool ProfileStore::updateCurves(const QString &id, const FanCurves &curves)
{
    const int index = customIndex(id);
    if (index < 0 || !validateCurves(curves).isEmpty())
        return false;
    QVector<Profile> custom = m_custom;
    custom[index].curves = curves;
    return replaceWith(custom);
}

bool ProfileStore::remove(const QString &id)
{
    const int index = customIndex(id);
    if (index < 0)
        return false;
    QVector<Profile> custom = m_custom;
    custom.removeAt(index);
    return replaceWith(custom);
}

} // namespace coreliquid

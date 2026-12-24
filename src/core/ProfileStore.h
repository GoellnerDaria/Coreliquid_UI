#pragma once

// Saved profiles. The built-in ones wrap the firmware modes and can't be
// changed; custom ones hold fan curves and persist in QSettings. Which profile is
// active isn't kept here, that is the daemon's to say.

#include "core/Curve.h"
#include "core/Protocol.h"

#include <QObject>
#include <QSettings>
#include <QVector>

#include <optional>

namespace coreliquid {

struct Profile {
    QString id;
    QString name;
    Mode mode = Mode::Smart;
    std::optional<FanCurves> curves; ///< Set exactly for custom profiles

    bool isCustom() const { return curves.has_value(); }
};

QString builtinProfileId(Mode mode);

/// The name in quotes, cut to a length that fits into a sentence. Names can have any
/// length, and one without spaces couldn't be wrapped.
QString quotedName(const QString &name);

class ProfileStore : public QObject {
    Q_OBJECT

public:
    /// Uses the application's QSettings by default; tests pass their own file.
    explicit ProfileStore(const QString &settingsFile = { }, QObject *parent = nullptr);

    /// Built-in profiles first, then custom ones in creation order.
    QVector<Profile> profiles() const;
    std::optional<Profile> profile(const QString &id) const;

    /// Each of these is refused on a built-in or unknown profile, and undone if it can't be
    /// written. Return the id of the new profile, or whether it worked.
    QString create(const QString &name, const FanCurves &curves);
    /// Adds a profile that already has an ID, so that the daemon's reports of it are
    /// recognised. Refused if the daemon wouldn't take the ID or it is in use.
    bool add(const QString &id, const QString &name, const FanCurves &curves);
    bool rename(const QString &id, const QString &name);
    bool updateCurves(const QString &id, const FanCurves &curves);
    bool remove(const QString &id);

signals:
    void changed();
    /// The disk may be full or the file read-only. Everything is as it was before.
    void writeFailed(const QString &file);

private:
    void load();
    /// Makes these the custom profiles, on disk and here, or changes nothing.
    bool replaceWith(const QVector<Profile> &custom);
    bool write(const QVector<Profile> &custom) const;
    /// Whether a profile can live under this ID: the daemon takes it, and it is free.
    bool isUsableId(const QString &id) const;
    int customIndex(const QString &id) const;

    QString m_file;
    QSettings::Format m_format;
    QVector<Profile> m_custom;
};

} // namespace coreliquid

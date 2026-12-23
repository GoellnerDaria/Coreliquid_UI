#pragma once

// Saved profiles. The built-in ones wrap the firmware modes and can't be
// changed; custom ones hold fan curves and persist in QSettings.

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

class ProfileStore : public QObject {
    Q_OBJECT

public:
    /// Uses the application's QSettings by default; tests pass their own file.
    explicit ProfileStore(const QString &settingsFile = { }, QObject *parent = nullptr);

    /// Built-in profiles first, then custom ones in creation order.
    QVector<Profile> profiles() const;
    std::optional<Profile> profile(const QString &id) const;

    QString activeId() const;
    void setActiveId(const QString &id);

    /// Each of these is refused on a built-in or unknown profile. Return the id
    /// of the new profile, or whether anything changed.
    QString create(const QString &name, const FanCurves &curves);
    QString duplicate(const QString &id, const QString &name);
    bool rename(const QString &id, const QString &name);
    bool updateCurves(const QString &id, const FanCurves &curves);
    bool remove(const QString &id);

signals:
    void changed();

private:
    void load();
    void save();
    int customIndex(const QString &id) const;

    QSettings m_settings;
    QVector<Profile> m_custom;
};

} // namespace coreliquid

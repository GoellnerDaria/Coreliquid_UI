#pragma once

// The tray icon: current temperature at a glance, quick profile switching, another icon
// while something is wrong, and a notification for what can't wait until the user looks.

#include "core/Diagnostics.h"
#include "core/DriverState.h"
#include "core/Problems.h"

#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

#include <optional>

namespace coreliquid {

class ProfileController;
class ProfileDrafts;
class ProfileStore;

class TrayController : public QObject {
    Q_OBJECT

public:
    TrayController(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
        ProfileController *controller, ProblemMonitor *problems, QObject *parent = nullptr);

    const QMenu *menu() const { return &m_menu; }
    const QSystemTrayIcon *icon() const { return &m_icon; }

signals:
    void showWindowRequested();
    void quitRequested();
    /// A desktop notification was sent.
    void notified(const QString &title);

private:
    void notify(const QString &title, const QString &message, Severity severity);
    void onApplyFailed(
        const QString &name, const QString &reason, bool justSaved, FailureCause cause);
    void onStatus();
    void rebuildMenu();
    void refreshIcon();
    QString toolTip() const;

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    ProblemMonitor *m_problems;
    QSystemTrayIcon m_icon;
    QMenu m_menu;
    std::optional<Severity> m_shown; ///< What the icon says now, nothing if all is well
    bool m_toldLost = false; ///< A failed change has already told that the driver is gone
    bool m_toldCoolerGone = false; ///< Likewise
};

} // namespace coreliquid

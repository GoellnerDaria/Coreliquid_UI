#pragma once

// The tray icon: current temperature at a glance, quick profile switching, and
// a notification when the driver goes away or something is wrong with the cooler.

#include "core/Diagnostics.h"

#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

namespace coreliquid {

class DriverState;
class ProblemMonitor;
class ProfileController;
class ProfileDrafts;
class ProfileStore;

class TrayController : public QObject {
    Q_OBJECT

public:
    TrayController(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
        ProfileController *controller, ProblemMonitor *problems, QObject *parent = nullptr);

    const QMenu *menu() const { return &m_menu; }

signals:
    void showWindowRequested();
    void quitRequested();
    /// A desktop notification was sent.
    void notified(const QString &title);

private:
    void notify(const QString &title, const QString &message);
    void rebuildMenu();
    void refreshToolTip();
    void onHealthChanged();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    ProblemMonitor *m_problems;
    QSystemTrayIcon m_icon;
    QMenu m_menu;
    Health m_notifiedHealth = Health::Connecting;
};

} // namespace coreliquid

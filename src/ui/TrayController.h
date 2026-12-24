#pragma once

// The tray icon: current temperature at a glance, quick profile switching, and
// a notification when the driver goes away while the window is hidden.

#include "core/Diagnostics.h"

#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

namespace coreliquid {

class DriverState;
class ProfileController;
class ProfileStore;

class TrayController : public QObject {
    Q_OBJECT

public:
    TrayController(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QObject *parent = nullptr);

    const QMenu *menu() const { return &m_menu; }

signals:
    void showWindowRequested();

private:
    void rebuildMenu();
    void refreshToolTip();
    void onHealthChanged();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QSystemTrayIcon m_icon;
    QMenu m_menu;
    Health m_notifiedHealth = Health::Connecting;
};

} // namespace coreliquid

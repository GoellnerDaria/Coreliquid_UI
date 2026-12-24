#pragma once

// The gear button. Its menu holds how the app itself behaves, and the versions.

#include <QToolButton>

class QAction;

namespace coreliquid {

class DriverState;

class SettingsButton : public QToolButton {
    Q_OBJECT

public:
    explicit SettingsButton(DriverState *driver, QWidget *parent = nullptr);

    /// Closing the window should leave the app in the tray.
    bool keepsRunningInTray() const;

signals:
    void autostartFailed(const QString &path);

private:
    void changeAutostart(bool enabled);
    void refreshDriverVersion();

    DriverState *m_driver;
    QAction *m_closeToTray;
    QAction *m_autostart;
    QAction *m_driverVersion;
};

} // namespace coreliquid

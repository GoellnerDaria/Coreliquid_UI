#pragma once

// How the app itself behaves: staying in the tray, and starting at login.

#include <QWidget>

class QCheckBox;

namespace coreliquid {

class SettingsBar : public QWidget {
    Q_OBJECT

public:
    explicit SettingsBar(QWidget *parent = nullptr);

    /// Closing the window should leave the app in the tray.
    bool keepsRunningInTray() const;

signals:
    void autostartFailed(const QString &path);

private:
    void changeAutostart(bool enabled);

    QCheckBox *m_closeToTray;
    QCheckBox *m_autostart;
};

} // namespace coreliquid

#pragma once

// Shown while the running profile isn't one the user has saved, or not as saved, with
// the way out.

#include <QWidget>

class QLabel;
class QPushButton;

namespace coreliquid {

class DriverState;
class ProfileController;
class ProfileStore;

class ActiveNote : public QWidget {
    Q_OBJECT

public:
    ActiveNote(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *parent = nullptr);

signals:
    /// The user has asked for the active profile to be added.
    void addRequested();

private:
    void refresh();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QLabel *m_text;
    QPushButton *m_add;
    QPushButton *m_applySaved;
};

} // namespace coreliquid

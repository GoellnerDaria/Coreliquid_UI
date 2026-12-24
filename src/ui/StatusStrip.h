#pragma once

// The live readings and what is active.

#include <QWidget>

class QLabel;

namespace coreliquid {

class DriverState;
class ProfileController;
class ProfileStore;

class StatusStrip : public QWidget {
    Q_OBJECT

public:
    StatusStrip(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *parent = nullptr);

private:
    void refresh();
    QString activeText() const;

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QLabel *m_temperature;
    QLabel *m_active;
    QLabel *m_speeds;
};

} // namespace coreliquid

#pragma once

// The live readings and what is active, along the top of the window.

#include <QFrame>

class QHBoxLayout;
class QLabel;

namespace coreliquid {

class DriverState;
class ElidedLabel;
class ProfileController;
class ProfileStore;

class StatusStrip : public QFrame {
    Q_OBJECT

public:
    /// The settings button goes into the corner.
    StatusStrip(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *settings, QWidget *parent = nullptr);

private:
    /// A caption with its value below, in the next column.
    QLabel *addSpeed(QHBoxLayout *speeds, const QString &caption);
    void refresh();
    QString activeText() const;

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QLabel *m_temperature;
    QLabel *m_pump;
    QLabel *m_radiator;
    QLabel *m_waterblock;
    ElidedLabel *m_active;
};

} // namespace coreliquid

#pragma once

// Asks systemd about the driver service and starts or restarts it. Going
// through D-Bus is what makes polkit show its normal password prompt.

#include "core/Diagnostics.h"

#include <QObject>

class QDBusMessage;

namespace coreliquid {

class ServiceControl : public QObject {
    Q_OBJECT

public:
    explicit ServiceControl(QObject *parent = nullptr);

public slots:
    void refresh();
    void start();
    void restart();

signals:
    void unitStateChanged(coreliquid::UnitState state);
    void actionStarted();
    /// An empty error means systemd accepted the request.
    void actionFinished(const QString &error);

private:
    void callUnitAction(const QString &method);
    void readProperties(const QString &unitPath);
    void setUnitState(UnitState state);

    UnitState m_state = UnitState::Unknown;
    bool m_refreshing = false;
};

} // namespace coreliquid

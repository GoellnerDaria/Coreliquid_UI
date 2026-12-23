#include "core/ServiceControl.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QVariantMap>

namespace coreliquid {

namespace {

    const auto kSystemd = QStringLiteral("org.freedesktop.systemd1");
    const auto kManagerPath = QStringLiteral("/org/freedesktop/systemd1");
    const auto kManagerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");

    // Long enough for someone to type a password into the polkit prompt
    constexpr int kActionTimeoutMs = 120000;

} // namespace

ServiceControl::ServiceControl(QObject *parent)
    : QObject(parent)
{
}

void ServiceControl::setUnitState(UnitState state)
{
    m_refreshing = false;
    if (m_state == state)
        return;
    m_state = state;
    emit unitStateChanged(state);
}

void ServiceControl::refresh()
{
    if (m_refreshing)
        return;
    m_refreshing = true;

    QDBusMessage message = QDBusMessage::createMethodCall(
        kSystemd, kManagerPath, kManagerInterface, QStringLiteral("LoadUnit"));
    message << QString::fromLatin1(kServiceUnit);
    auto *watcher
        = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(
        watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
            call->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *call;
            if (reply.isError())
                setUnitState(UnitState::Unknown);
            else
                readProperties(reply.value().path());
        });
}

void ServiceControl::readProperties(const QString &unitPath)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kSystemd, unitPath,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    message << QStringLiteral("org.freedesktop.systemd1.Unit");
    auto *watcher
        = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(
        watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
            call->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *call;
            if (reply.isError()) {
                setUnitState(UnitState::Unknown);
                return;
            }
            const QVariantMap properties = reply.value();
            const QString load = properties.value(QStringLiteral("LoadState")).toString();
            const QString active = properties.value(QStringLiteral("ActiveState")).toString();
            if (load == QLatin1String("not-found"))
                setUnitState(UnitState::NotInstalled);
            else if (active == QLatin1String("failed"))
                setUnitState(UnitState::Failed);
            else if (active == QLatin1String("active"))
                setUnitState(UnitState::Active);
            else
                setUnitState(UnitState::Inactive);
        });
}

void ServiceControl::start()
{
    callUnitAction(QStringLiteral("StartUnit"));
}

void ServiceControl::restart()
{
    callUnitAction(QStringLiteral("RestartUnit"));
}

void ServiceControl::callUnitAction(const QString &method)
{
    QDBusMessage message
        = QDBusMessage::createMethodCall(kSystemd, kManagerPath, kManagerInterface, method);
    message << QString::fromLatin1(kServiceUnit) << QStringLiteral("replace");
    message.setInteractiveAuthorizationAllowed(true);

    emit actionStarted();
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, kActionTimeoutMs), this);
    connect(
        watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
            call->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *call;
            emit actionFinished(reply.isError() ? reply.error().message() : QString());
            refresh();
        });
}

} // namespace coreliquid

#include "core/Session.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QEventLoop>
#include <QTimer>

namespace coreliquid {

bool isSessionEnding()
{
    // The user is waiting for a window to close
    constexpr int kTimeoutMs = 300;
    QDBusMessage question = QDBusMessage::createMethodCall(QStringLiteral("org.kde.ksmserver"),
        QStringLiteral("/KSMServer"), QStringLiteral("org.kde.KSMServerInterface"),
        QStringLiteral("isShuttingDown"));
    question.setAutoStartService(false);
    const QDBusMessage answer
        = QDBusConnection::sessionBus().call(question, QDBus::Block, kTimeoutMs);
    return answer.type() == QDBusMessage::ReplyMessage && answer.arguments().value(0).toBool();
}

void waitForTray(QEventLoop &loop, std::chrono::milliseconds limit)
{
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    const auto service = QStringLiteral("org.kde.StatusNotifierWatcher");
    // Watched first, so that it can't appear unnoticed in between
    const QDBusServiceWatcher watcher(service, bus, QDBusServiceWatcher::WatchForRegistration);
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceRegistered, &loop, &QEventLoop::quit);
    if (bus.interface()->isServiceRegistered(service))
        return;
    QTimer::singleShot(limit, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace coreliquid

#include "core/Session.h"

#include <QDBusConnection>
#include <QDBusMessage>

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

} // namespace coreliquid

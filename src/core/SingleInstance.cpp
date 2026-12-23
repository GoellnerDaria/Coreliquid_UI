#include "core/SingleInstance.h"

#include <QLocalSocket>

#include <unistd.h>

namespace coreliquid {

namespace {

    constexpr int kConnectTimeoutMs = 500;

} // namespace

QString defaultInstanceName()
{
    return QStringLiteral("coreliquid-ui-%1").arg(getuid());
}

SingleInstance::SingleInstance(const QString &name, QObject *parent)
    : QObject(parent)
    , m_name(name)
{
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *client = m_server.nextPendingConnection()) {
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            client->disconnectFromServer();
            emit showRequested();
        }
    });
}

bool SingleInstance::claim()
{
    QLocalSocket other;
    other.connectToServer(m_name);
    if (other.waitForConnected(kConnectTimeoutMs))
        return false;

    // Nobody answered, so a leftover name is from a crashed instance
    QLocalServer::removeServer(m_name);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    return m_server.listen(m_name);
}

} // namespace coreliquid

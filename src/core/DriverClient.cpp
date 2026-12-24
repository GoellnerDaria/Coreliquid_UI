#include "core/DriverClient.h"

#include <QLocalSocket>

#include <sys/socket.h>

namespace coreliquid {

namespace {

    // The daemon answers in under 256 bytes; anything larger isn't the daemon
    constexpr qsizetype kMaximumAnswer = 4096;

    TransportError transportError(QLocalSocket::LocalSocketError error)
    {
        switch (error) {
        case QLocalSocket::ServerNotFoundError:
            return TransportError::NotFound;
        case QLocalSocket::SocketAccessError:
            return TransportError::AccessDenied;
        case QLocalSocket::ConnectionRefusedError:
            return TransportError::ConnectionRefused;
        case QLocalSocket::SocketTimeoutError:
            return TransportError::Timeout;
        default:
            return TransportError::Other;
        }
    }

    /// Who listens at the other end of a connected socket, or 0. The kernel remembers it from
    /// when that process called listen(), so this costs the daemon nothing.
    pid_t peerOf(const QLocalSocket &socket)
    {
        ucred peer { };
        socklen_t size = sizeof(peer);
        const int fd = static_cast<int>(socket.socketDescriptor());
        return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 ? peer.pid : 0;
    }

} // namespace

DriverClient::DriverClient(const QString &path, std::chrono::milliseconds timeout, QObject *parent)
    : QObject(parent)
    , m_path(path)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(timeout);
    connect(&m_timer, &QTimer::timeout, this, [this] { finish(TransportError::Timeout); });
}

void DriverClient::request(const QString &command, Callback callback)
{
    m_queue.enqueue({ command, std::move(callback) });
    scheduleNext();
}

void DriverClient::scheduleNext()
{
    if (m_socket || m_scheduled || m_queue.isEmpty())
        return;
    m_scheduled = true;
    QMetaObject::invokeMethod(this, &DriverClient::startNext, Qt::QueuedConnection);
}

void DriverClient::startNext()
{
    m_scheduled = false;
    if (m_socket || m_queue.isEmpty())
        return;

    m_current = m_queue.dequeue();
    m_buffer.clear();
    m_peer = 0;
    m_socket = new QLocalSocket(this);

    connect(m_socket, &QLocalSocket::connected, this, [this] {
        m_peer = peerOf(*m_socket);
        m_socket->write(m_current.command.toLatin1() + '\n');
        m_socket->flush();
    });
    connect(m_socket, &QLocalSocket::readyRead, this, [this] {
        m_buffer += m_socket->readAll();
        if (m_buffer.size() > kMaximumAnswer)
            finish(TransportError::Other, QStringLiteral("answer too long"));
    });
    connect(m_socket, &QLocalSocket::disconnected, this, [this] {
        m_buffer += m_socket->readAll();
        finish(m_buffer.isEmpty() ? TransportError::NoAnswer : TransportError::None);
    });
    connect(
        m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError error) {
            // The daemon hanging up is the normal end of a request
            if (error != QLocalSocket::PeerClosedError)
                finish(transportError(error), m_socket->errorString());
        });

    m_timer.start();
    m_socket->connectToServer(m_path);
}

void DriverClient::finish(TransportError error, const QString &detail)
{
    if (!m_socket)
        return;

    m_timer.stop();
    m_socket->disconnect(this);
    m_socket->abort();
    m_socket->deleteLater();
    m_socket = nullptr;

    DriverReply reply;
    reply.error = error;
    reply.detail = detail;
    reply.daemon = m_peer;
    if (error == TransportError::None)
        reply.answer = QString::fromLatin1(m_buffer.left(m_buffer.indexOf('\n'))).trimmed();

    const Callback callback = std::move(m_current.callback);
    m_current = { };
    if (callback)
        callback(reply);
    scheduleNext();
}

} // namespace coreliquid

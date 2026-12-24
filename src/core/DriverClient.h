#pragma once

// The transport to the daemon: one command per connection, sent in a single
// write straight after connecting, answer read to EOF (interface.md section 3).
// Requests go through one queue, so there is never more than one connection.
// QLocalSocket is asynchronous, so none of this blocks the UI thread.

#include "core/Protocol.h"

#include <QObject>
#include <QQueue>
#include <QTimer>

#include <functional>

#include <sys/types.h>

class QLocalSocket;

namespace coreliquid {

/// Why a request got no answer. Each maps to a different fix for the user.
enum class TransportError {
    None,
    NotFound, ///< ENOENT: no socket, the daemon isn't running
    AccessDenied, ///< EACCES: not allowed to reach the socket
    ConnectionRefused, ///< ECONNREFUSED: stale socket, nothing listening
    Timeout,
    NoAnswer, ///< Connection closed without a single byte
    Other,
};

struct DriverReply {
    TransportError error = TransportError::None;
    QString answer; ///< The answer line, without its newline
    QString detail; ///< Socket error text, for anything unexpected
    pid_t daemon = 0; ///< The process that answered. Another one means a restart.

    bool isOk() const
    {
        return error == TransportError::None && answer.startsWith(QLatin1String("OK"));
    }
};

class DriverClient : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const DriverReply &)>;

    explicit DriverClient(const QString &path = socketPath(),
        std::chrono::milliseconds timeout = kRequestTimeout, QObject *parent = nullptr);

    /// Queues a command. The callback runs on this object's thread.
    void request(const QString &command, Callback callback);

private:
    struct Request {
        QString command;
        Callback callback;
    };

    void scheduleNext();
    void startNext();
    void finish(TransportError error, const QString &detail = { });

    QString m_path;
    QQueue<Request> m_queue;
    Request m_current;
    QLocalSocket *m_socket = nullptr;
    QByteArray m_buffer;
    pid_t m_peer = 0;
    QTimer m_timer;
    bool m_scheduled = false;
};

} // namespace coreliquid

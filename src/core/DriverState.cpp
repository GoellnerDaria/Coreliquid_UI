#include "core/DriverState.h"

#include <QCoreApplication>

namespace coreliquid {

DriverState::DriverState(DriverClient *client, QObject *parent)
    : QObject(parent)
    , m_client(client)
    , m_health(describeHealth(Health::Connecting))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &DriverState::poll);
}

void DriverState::start()
{
    poll();
}

void DriverState::pollNow()
{
    m_timer.stop();
    poll();
}

void DriverState::schedule(std::chrono::milliseconds delay)
{
    m_timer.start(delay);
}

void DriverState::poll()
{
    if (m_pollInFlight)
        return;
    m_pollInFlight = true;
    m_client->request(QStringLiteral("STATUS"), [this](const DriverReply &reply) {
        m_pollInFlight = false;
        if (reply.error == TransportError::None && parseStatus(reply.answer))
            handleStatus(reply);
        else
            handleFailure(reply);
    });
}

void DriverState::handleStatus(const DriverReply &reply)
{
    m_status = parseStatus(reply.answer);
    schedule(kPollInterval);

    if (isConnected()) {
        emit statusChanged();
        return;
    }

    // Capabilities can differ after any reconnect: the daemon may be a new build
    m_client->request(QStringLiteral("CAPS"), [this](const DriverReply &capsReply) {
        if (capsReply.error != TransportError::None) {
            handleFailure(capsReply);
            return;
        }
        m_caps = parseCaps(capsReply.answer);
        m_failing = false;
        setHealth(Health::Healthy);
        emit capsChanged();
        emit reconnected();
        emit statusChanged();
    });
}

void DriverState::handleFailure(const DriverReply &reply)
{
    m_lastError = reply.error;
    m_failing = true;
    setHealth(classifyFailure(reply.error, queryGroupState(), m_unit));
    schedule(kBackoffInterval);
    emit pollFailed();
}

void DriverState::setUnitState(UnitState state)
{
    m_unit = state;
    if (m_failing)
        setHealth(classifyFailure(m_lastError, queryGroupState(), m_unit));
}

void DriverState::setHealth(Health health)
{
    if (m_health.health == health)
        return;
    m_health = describeHealth(health);
    emit healthChanged();
}

QString DriverState::describeError(const DriverReply &reply) const
{
    if (reply.error != TransportError::None)
        return describeHealth(classifyFailure(reply.error, queryGroupState(), m_unit)).title;
    return reply.answer.startsWith(QLatin1String("ERR ")) ? reply.answer.mid(4) : reply.answer;
}

void DriverState::setMode(Mode mode, Done done)
{
    m_client->request(modeCommand(mode), [this, done = std::move(done)](const DriverReply &reply) {
        done(reply.isOk() ? QString() : describeError(reply));
        pollNow();
    });
}

void DriverState::applyCurves(const FanCurves &curves, Done done)
{
    sendCurves(curveCommands(curves), std::move(done));
}

void DriverState::sendCurves(QStringList commands, Done done)
{
    if (commands.isEmpty()) {
        setMode(Mode::Customize, std::move(done));
        return;
    }
    const QString command = commands.takeFirst();
    m_client->request(command,
        [this, commands = std::move(commands), done = std::move(done)](const DriverReply &reply) {
            if (reply.isOk())
                sendCurves(commands, done);
            else
                done(describeError(reply));
        });
}

} // namespace coreliquid

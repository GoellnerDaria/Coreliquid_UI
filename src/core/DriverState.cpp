#include "core/DriverState.h"

#include <QCoreApplication>

namespace coreliquid {

DriverState::DriverState(DriverClient *client, const PollIntervals &intervals, QObject *parent)
    : QObject(parent)
    , m_client(client)
    , m_intervals(intervals)
    , m_health(describeHealth(Health::Connecting))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &DriverState::poll);
}

void DriverState::start()
{
    m_started = true;
    pollNow();
}

void DriverState::setWatched(bool watched)
{
    if (m_watched == watched)
        return;
    m_watched = watched;
    if (watched && m_started)
        pollNow();
}

void DriverState::pollNow()
{
    // The answer under way may predate whatever the caller wants to see
    if (m_pollInFlight) {
        m_pollAgain = true;
        return;
    }
    m_timer.stop();
    poll();
}

void DriverState::poll()
{
    m_pollInFlight = true;
    m_client->request(QStringLiteral("STATUS"), [this](const DriverReply &reply) {
        if (reply.error == TransportError::None && parseStatus(reply.answer))
            handleStatus(reply);
        else
            handleFailure(reply);
    });
}

void DriverState::finishPoll()
{
    m_pollInFlight = false;
    if (m_pollAgain) {
        m_pollAgain = false;
        poll();
    }
    else {
        m_timer.start(!m_watched ? m_intervals.unwatched
                : m_failing      ? m_intervals.backoff
                                 : m_intervals.watched);
    }
}

void DriverState::handleStatus(const DriverReply &reply)
{
    noteDaemon(reply);
    m_status = parseStatus(reply.answer);

    if (!m_capsCurrent) {
        m_client->request(QStringLiteral("CAPS"),
            [this](const DriverReply &capsReply) { handleCaps(capsReply); });
        return;
    }
    finishPoll();
    emit statusChanged();
}

/// The daemon may be another build after any restart, an older one too. An update can restart
/// it between two polls, so that none of them fails.
void DriverState::noteDaemon(const DriverReply &reply)
{
    if (reply.error != TransportError::None)
        return;
    if (reply.daemon != m_daemon || isCurvesUnsupported(reply.answer))
        m_capsCurrent = false;
    m_daemon = reply.daemon;
}

void DriverState::handleCaps(const DriverReply &reply)
{
    // No answer says nothing about the driver's age
    if (reply.error != TransportError::None) {
        handleFailure(reply);
        return;
    }
    noteDaemon(reply);
    m_capsCurrent = true;
    const DriverCaps caps = parseCaps(reply.answer);
    const bool changed = caps != m_caps;
    m_caps = caps;
    m_failing = false;
    finishPoll();
    setHealth(m_caps.isOutdated() ? Health::DriverOutdated : Health::Healthy);
    if (changed)
        emit capsChanged();
    emit statusChanged();
}

Health DriverState::classify(TransportError error) const
{
    // Looking the group up can go as far as a directory server, so not on every failed poll
    const GroupState group
        = error == TransportError::AccessDenied ? queryGroupState() : GroupState::Member;
    return classifyFailure(error, group, m_unit);
}

void DriverState::handleFailure(const DriverReply &reply)
{
    m_lastError = reply.error;
    m_failing = true;
    m_capsCurrent = false;
    setHealth(classify(reply.error));
    finishPoll();
    emit pollFailed();
}

void DriverState::setUnitState(UnitState state)
{
    m_unit = state;
    if (m_failing)
        setHealth(classify(m_lastError));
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
        return describeHealth(classify(reply.error)).title;
    return reply.answer.startsWith(QLatin1String("ERR ")) ? reply.answer.mid(4) : reply.answer;
}

QString DriverState::curvesUnavailableReason() const
{
    // One that is outdated can have curves, but not the command this app sends
    if (m_caps.curves && !m_caps.isOutdated())
        return { };
    if (!isConnected())
        return tr("The driver is not reachable.");
    if (m_caps.isOutdated())
        return tr("Please update the driver to use custom fan curves.");
    return tr("The installed driver does not support custom fan curves. The built-in modes still "
              "work.");
}

void DriverState::setMode(Mode mode, Done done)
{
    DriverStatus outcome;
    outcome.mode = mode;
    sendChange(modeCommand(mode), outcome, std::move(done));
}

void DriverState::setProfile(const QString &id, const FanCurves &curves, Done done)
{
    DriverStatus outcome;
    outcome.mode = Mode::Customize;
    outcome.profileId = id;
    sendChange(profileCommand(id, curves), outcome, std::move(done));
}

void DriverState::sendChange(const QString &command, const DriverStatus &outcome, Done done)
{
    m_client->request(command, [this, outcome, done = std::move(done)](const DriverReply &reply) {
        noteDaemon(reply);
        ChangeResult result;
        if (reply.isOk()) {
            result.saved = !isUnsaved(reply.answer);
            // OK is the daemon saying what is active now, as good as a STATUS
            if (m_status) {
                m_status->mode = outcome.mode;
                m_status->profileId = outcome.profileId;
            }
        }
        else {
            result.error = describeError(reply);
            if (reply.error != TransportError::None)
                result.cause = FailureCause::DriverLost;
            else if (isCoolerGone(reply.answer))
                result.cause = FailureCause::CoolerGone;
        }
        done(result);
        pollNow();
    });
}

void DriverState::readProfile(ProfileRead done)
{
    m_client->request(
        QStringLiteral("GETPROFILE"), [this, done = std::move(done)](const DriverReply &reply) {
            noteDaemon(reply);
            if (!reply.isOk()) {
                done(std::nullopt, describeError(reply));
                return;
            }
            const std::optional<StoredProfile> profile = parseStoredProfile(reply.answer);
            done(profile, profile ? QString() : describeHealth(Health::ProtocolError).title);
        });
}

} // namespace coreliquid

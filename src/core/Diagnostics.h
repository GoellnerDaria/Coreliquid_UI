#pragma once

// Turns "the socket failed" into what actually went wrong and how to fix it
// (interface.md section 6).

#include "core/DriverClient.h"

#include <QString>

namespace coreliquid {

enum class Health {
    Connecting,
    Healthy,
    NotInstalled,
    NotRunning,
    ServiceFailed,
    GroupMissing,
    NotInGroup,
    NeedsRelogin,
    SocketRestricted, ///< In the group, but the running daemon's socket isn't
    StaleSocket,
    NotResponding,
    ProtocolError,
    DriverOutdated, ///< Reachable, but too old to switch profiles with
};

enum class UnitState { Unknown, Active, Inactive, Failed, NotInstalled };

/// Relation of this process to the control group.
enum class GroupState {
    Member,
    NotMember,
    NeedsRelogin, ///< In the group database, but this session started before that
    Missing,
};

enum class Severity {
    Warning, ///< Something is limited, the cooler is fine
    Critical, ///< The cooler can't be controlled
    Urgent, ///< The hardware is in danger
};

struct HealthReport {
    Health health = Health::Connecting;
    Severity severity = Severity::Critical;
    QString title;
    QString message;
    QString fixCommand; ///< Empty when there is nothing to run
    QString helpUrl; ///< Installation instructions. Empty when they wouldn't help.
    bool canStart = false; ///< Offer to start the service
    bool canRestart = false; ///< Offer to restart the service

    bool isProblem() const { return health != Health::Healthy && health != Health::Connecting; }
};

/// Group state from the facts: does the group exist, does this process have
/// it, does the group database list the user.
GroupState classifyGroup(bool groupExists, bool inProcessGroups, bool listedInDatabase);

/// Looks those facts up for the current process.
GroupState queryGroupState();

/// Which failure this is. Pure, so every path can be tested.
Health classifyFailure(TransportError error, GroupState group, UnitState unit);

HealthReport describeHealth(Health health);

} // namespace coreliquid

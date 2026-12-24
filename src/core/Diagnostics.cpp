#include "core/Diagnostics.h"

#include <QCoreApplication>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Diagnostics", text);
    }

    QString unitName()
    {
        return QString::fromLatin1(kServiceUnit).remove(QStringLiteral(".service"));
    }

    const auto kDriverInstructions = QStringLiteral(
        "https://github.com/GoellnerDaria/coreliquid_driver_controll_sockets#readme");

} // namespace

GroupState classifyGroup(bool groupExists, bool inProcessGroups, bool listedInDatabase)
{
    if (!groupExists)
        return GroupState::Missing;
    if (inProcessGroups)
        return GroupState::Member;
    return listedInDatabase ? GroupState::NeedsRelogin : GroupState::NotMember;
}

GroupState queryGroupState()
{
    const group *entry = getgrnam(kControlGroup);
    if (!entry)
        return classifyGroup(false, false, false);
    const gid_t gid = entry->gr_gid;

    bool listed = false;
    if (const passwd *user = getpwuid(getuid())) {
        listed = user->pw_gid == gid;
        // getpwuid and getgrnam may share static storage: look the group up again
        const std::string name = user->pw_name;
        if (const group *again = getgrnam(kControlGroup)) {
            for (char **member = again->gr_mem; member && *member; ++member)
                listed = listed || name == *member;
        }
    }

    const int count = getgroups(0, nullptr);
    std::vector<gid_t> groups(count > 0 ? count : 0);
    if (count > 0 && getgroups(count, groups.data()) < 0)
        groups.clear();
    const bool inProcess = geteuid() == 0 || getegid() == gid
        || std::find(groups.begin(), groups.end(), gid) != groups.end();
    return classifyGroup(true, inProcess, listed);
}

Health classifyFailure(TransportError error, GroupState group, UnitState unit)
{
    switch (error) {
    case TransportError::None:
        return Health::ProtocolError;
    case TransportError::NotFound:
        if (unit == UnitState::NotInstalled)
            return Health::NotInstalled;
        return unit == UnitState::Failed ? Health::ServiceFailed : Health::NotRunning;
    case TransportError::AccessDenied:
        switch (group) {
        case GroupState::Missing:
            return Health::GroupMissing;
        case GroupState::NotMember:
            return Health::NotInGroup;
        case GroupState::NeedsRelogin:
            return Health::NeedsRelogin;
        case GroupState::Member:
            return Health::SocketRestricted;
        }
        return Health::SocketRestricted;
    case TransportError::ConnectionRefused:
        return Health::StaleSocket;
    case TransportError::Timeout:
        return Health::NotResponding;
    case TransportError::NoAnswer:
    case TransportError::Other:
        return Health::ProtocolError;
    }
    return Health::ProtocolError;
}

HealthReport describeHealth(Health health)
{
    HealthReport report;
    report.health = health;
    const QString unit = unitName();

    switch (health) {
    case Health::Connecting:
        report.title = tr("Connecting to the driver…");
        break;
    case Health::Healthy:
        report.title = tr("Connected");
        break;
    case Health::NotInstalled:
        report.title = tr("The driver is not installed");
        report.message = tr("This app needs the coreliquid driver, which runs as the service %1. "
                            "The instructions show how to install and start it.")
                             .arg(unit);
        report.helpUrl = kDriverInstructions;
        break;
    case Health::NotRunning:
        report.title = tr("The driver service is not running");
        report.message = tr("Cooling settings cannot be read or changed until it is started.");
        report.fixCommand = QStringLiteral("sudo systemctl start %1").arg(unit);
        report.canStart = true;
        break;
    case Health::ServiceFailed:
        report.title = tr("The driver service has failed");
        report.message = tr("It stopped because of an error. Its log says why.");
        report.fixCommand = QStringLiteral("journalctl -u %1 -n 50 --no-pager").arg(unit);
        report.canRestart = true;
        break;
    case Health::GroupMissing:
        report.title = tr("The coreliquid group does not exist");
        report.message = tr("Access to the driver is limited to this group. Create it, add "
                            "yourself, then log out and back in.");
        report.fixCommand
            = QStringLiteral("sudo groupadd -f coreliquid && sudo usermod -aG coreliquid $USER");
        break;
    case Health::NotInGroup:
        report.title = tr("You are not allowed to control the driver");
        report.message = tr("Add yourself to the coreliquid group, then log out and back in.");
        report.fixCommand = QStringLiteral("sudo usermod -aG coreliquid $USER");
        break;
    case Health::NeedsRelogin:
        report.title = tr("Log out and back in to finish setup");
        report.message = tr("You have been added to the coreliquid group, but this session "
                            "started before that. If this message is still here afterwards, "
                            "restart the computer.");
        break;
    case Health::SocketRestricted:
        report.title = tr("The driver is not accepting your connection");
        report.message = tr("You are in the coreliquid group, but the running driver's socket "
                            "is not. Restarting the service fixes this.");
        report.fixCommand = QStringLiteral("sudo systemctl restart %1").arg(unit);
        report.canRestart = true;
        break;
    case Health::StaleSocket:
        report.title = tr("The driver stopped unexpectedly");
        report.message = tr("It left its socket behind and nothing is listening on it.");
        report.fixCommand = QStringLiteral("sudo systemctl restart %1").arg(unit);
        report.canRestart = true;
        break;
    case Health::NotResponding:
        report.title = tr("The driver is not responding");
        report.message = tr("It accepted the connection but gave no answer in time. "
                            "Retrying every few seconds.");
        report.fixCommand = QStringLiteral("sudo systemctl restart %1").arg(unit);
        report.canRestart = true;
        break;
    case Health::ProtocolError:
        report.title = tr("The driver sent an unexpected answer");
        report.message = tr("This version of the app may not match the installed driver.");
        break;
    case Health::DriverOutdated:
        report.severity = Severity::Warning;
        report.title = tr("Please update the driver");
        report.message = tr("The running driver is too old for this app. You can watch the "
                            "cooler, but not switch profiles. Install the current driver, then "
                            "restart its service.");
        report.helpUrl = kDriverInstructions;
        break;
    }
    return report;
}

} // namespace coreliquid

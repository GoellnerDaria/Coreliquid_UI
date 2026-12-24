// DriverClient, DriverState and ProfileController against an in-process fake of
// the daemon's one-command-per-connection behaviour.

#include "OtherProcess.h"
#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"

#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

#include <functional>
#include <memory>

using namespace coreliquid;
using namespace std::chrono_literals;

namespace {

class FakeDaemon : public QObject {
public:
    explicit FakeDaemon(const QString &path)
    {
        QLocalServer::removeServer(path);
        m_server.listen(path);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *client = m_server.nextPendingConnection()) {
                connect(client, &QLocalSocket::readyRead, this, [this, client] {
                    const QString command = QString::fromLatin1(client->readAll()).trimmed();
                    commands << command;
                    ++active;
                    maxActive = qMax(maxActive, active);
                    if (silent)
                        return;
                    client->write(answer(command).toLatin1() + '\n');
                    client->flush();
                    client->disconnectFromServer();
                    --active;
                });
                connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            }
        });
    }

    QString answer(const QString &command) const
    {
        if (handler) {
            const QString custom = handler(command);
            if (!custom.isEmpty())
                return custom;
        }
        if (command == QLatin1String("STATUS"))
            return QStringLiteral("OK mode=%1 temp=50").arg(mode)
                + (mode == 3 ? QStringLiteral(" profile=") + profileId : QString());
        if (command == QLatin1String("GETPROFILE"))
            return QStringLiteral("OK id=%1 radiator=%2 waterblock=%3 pump=%4")
                .arg(profileId, serializeCurve(curves.radiator), serializeCurve(curves.waterblock),
                    serializeCurve(curves.pump));
        if (command == QLatin1String("CAPS"))
            return caps;
        if (command.startsWith(QLatin1String("MODE "))) {
            const_cast<FakeDaemon *>(this)->mode = command.mid(5).toInt();
            return QStringLiteral("OK");
        }
        if (command.startsWith(QLatin1String("PROFILE "))) {
            const QStringList parts = command.split(QLatin1Char(' '));
            const_cast<FakeDaemon *>(this)->runProfile(
                parts[1], { *parseCurve(parts[2]), *parseCurve(parts[3]), *parseCurve(parts[4]) });
            return QStringLiteral("OK");
        }
        return QStringLiteral("ERR unknown command");
    }

    /// Also what coreliquidctl does behind the UI's back
    void runProfile(const QString &id, const FanCurves &profileCurves)
    {
        mode = 3;
        profileId = id;
        curves = profileCurves;
    }

    /// Too quick for a poll to fail
    void restart() { listenFromAnotherProcess(m_server); }

    /// The requests that change something
    QStringList writes() const
    {
        return commands.filter(QRegularExpression(QStringLiteral("^(MODE|PROFILE) ")));
    }

    QStringList commands;
    QString caps = QStringLiteral("ERR unknown command");
    std::function<QString(const QString &)> handler;
    int mode = 5;
    QString profileId;
    FanCurves curves;
    int active = 0;
    int maxActive = 0;
    bool silent = false;

private:
    QLocalServer m_server;
};

const auto kCapsCurves = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=1 rpm=0");

/// The core of the app, as main() wires it up
struct App {
    App(const QString &socket, const QString &settings, std::chrono::milliseconds timeout = 2s)
        : client(socket, timeout)
        , store(settings)
    {
    }

    DriverClient client;
    DriverState state { &client };
    ProfileStore store;
    ProfileDrafts drafts { &store };
    ProfileController controller { &state, &store, &drafts };
};

FanCurves louderCurves()
{
    FanCurves curves = defaultFanCurves();
    curves.radiator[0].duty = 44;
    return curves;
}

} // namespace

class TestDriver : public QObject {
    Q_OBJECT

    QString sock() const { return m_dir.filePath(QStringLiteral("s.sock")); }
    QString ini() const { return m_dir.filePath(QStringLiteral("p.ini")); }

    QTemporaryDir m_dir;

    DriverReply roundTrip(DriverClient &client, const QString &command)
    {
        DriverReply result;
        bool done = false;
        client.request(command, [&](const DriverReply &reply) {
            result = reply;
            done = true;
        });
        [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 5000); }();
        return result;
    }

    static bool poll(App &app)
    {
        QSignalSpy polled(&app.state, &DriverState::statusChanged);
        app.state.pollNow();
        return polled.wait(3000);
    }

private slots:
    void cleanup() { QFile::remove(ini()); }

    void answersAreReturnedWithoutNewline()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        const DriverReply reply = roundTrip(client, QStringLiteral("STATUS"));
        QCOMPARE(reply.error, TransportError::None);
        QCOMPARE(reply.answer, QStringLiteral("OK mode=5 temp=50"));
        QVERIFY(reply.isOk());
        QCOMPARE(daemon.commands, QStringList { QStringLiteral("STATUS") });
    }

    void errAnswerIsNotOk()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        const DriverReply reply = roundTrip(client, QStringLiteral("NOPE"));
        QCOMPARE(reply.error, TransportError::None);
        QVERIFY(!reply.isOk());
    }

    void requestsAreSerializedInOrder()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        int finished = 0;
        const QStringList sent = { QStringLiteral("MODE 0"), QStringLiteral("MODE 1"),
            QStringLiteral("MODE 2"), QStringLiteral("MODE 4") };
        for (const QString &command : sent)
            client.request(command, [&](const DriverReply &) { ++finished; });
        QTRY_COMPARE_WITH_TIMEOUT(finished, 4, 5000);
        QCOMPARE(daemon.commands, sent);
        QCOMPARE(daemon.maxActive, 1);
    }

    void missingSocketIsNotFound()
    {
        DriverClient client(m_dir.filePath(QStringLiteral("absent.sock")));
        QCOMPARE(roundTrip(client, QStringLiteral("PING")).error, TransportError::NotFound);
    }

    void plainFileIsRefused()
    {
        const QString path = m_dir.filePath(QStringLiteral("plain.sock"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        DriverClient client(path);
        QCOMPARE(
            roundTrip(client, QStringLiteral("PING")).error, TransportError::ConnectionRefused);
    }

    void unreadableSocketIsAccessDenied()
    {
        if (geteuid() == 0)
            QSKIP("root ignores file permissions");
        FakeDaemon daemon(sock());
        QVERIFY(QFile::setPermissions(sock(), QFile::Permissions()));
        DriverClient client(sock());
        QCOMPARE(roundTrip(client, QStringLiteral("PING")).error, TransportError::AccessDenied);
    }

    void silentDaemonTimesOutAndQueueContinues()
    {
        FakeDaemon daemon(sock());
        daemon.silent = true;
        DriverClient client(sock(), 150ms);
        QCOMPARE(roundTrip(client, QStringLiteral("PING")).error, TransportError::Timeout);
        daemon.silent = false;
        QVERIFY(roundTrip(client, QStringLiteral("PING")).error != TransportError::Timeout);
    }

    void stateBecomesHealthyAndLearnsCaps()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        DriverClient client(sock());
        DriverState state(&client);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        QVERIFY(state.caps().curves);
        QCOMPARE(state.status()->temperature, 50);
    }

    void stateFromOldDaemonIsOutdated()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        DriverState state(&client);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        QCOMPARE(state.caps().version, 1);
        QCOMPARE(state.health().health, Health::DriverOutdated);
    }

    void stateReportsMissingDaemon()
    {
        DriverClient client(m_dir.filePath(QStringLiteral("absent.sock")));
        DriverState state(&client);
        QSignalSpy failed(&state, &DriverState::pollFailed);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(state.health().health, Health::NotRunning);
        state.setUnitState(UnitState::Failed);
        QCOMPARE(state.health().health, Health::ServiceFailed);
    }

    void pollsLessWhileNobodyIsLooking_data()
    {
        QTest::addColumn<bool>("reachable");
        QTest::newRow("answering driver") << true;
        QTest::newRow("no driver") << false;
    }

    void pollsLessWhileNobodyIsLooking()
    {
        QFETCH(bool, reachable);
        std::unique_ptr<FakeDaemon> daemon;
        if (reachable)
            daemon = std::make_unique<FakeDaemon>(sock());
        DriverClient client(reachable ? sock() : m_dir.filePath(QStringLiteral("absent.sock")));
        DriverState state(&client, { .watched = 30ms, .unwatched = 700ms, .backoff = 60ms });
        QSignalSpy polled(
            &state, reachable ? &DriverState::statusChanged : &DriverState::pollFailed);
        state.setWatched(false);
        state.setWatched(true);
        QTest::qWait(50);
        QCOMPARE(polled.size(), 0); // not before it is started

        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(polled.size() >= 4, 2000);

        state.setWatched(false);
        QTest::qWait(150); // the poll that was due
        polled.clear();
        QTest::qWait(400);
        QVERIFY2(polled.size() <= 1, qPrintable(QString::number(polled.size())));

        // At once, not when the long interval ends
        polled.clear();
        state.setWatched(true);
        QTRY_VERIFY_WITH_TIMEOUT(polled.size() >= 1, 200);
        QTRY_VERIFY_WITH_TIMEOUT(polled.size() >= 4, 2000);
    }

    void readsRealUnitState()
    {
        // Needs a machine with the service installed, so it's opt-in
        if (qEnvironmentVariableIsEmpty("CORELIQUID_TEST_SYSTEMD"))
            QSKIP("set CORELIQUID_TEST_SYSTEMD to query the real unit");
        ServiceControl service;
        QSignalSpy changed(&service, &ServiceControl::unitStateChanged);
        service.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(changed.size(), 1, 3000);
        QCOMPARE(changed.first().at(0).value<UnitState>(), UnitState::Active);
    }

    void reportedModeIsShownAndNeverOverridden()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.mode = 2;
        App app(sock(), ini());
        QVERIFY(app.controller.activeId().isEmpty()); // nobody has said yet
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), builtinProfileId(Mode::Game), 3000);
        QCOMPARE(app.controller.activeName(), QStringLiteral("Game"));

        daemon.mode = 1; // as if coreliquidctl had switched it
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), builtinProfileId(Mode::Balance), 3000);
        QCOMPARE(daemon.writes(), QStringList());
    }

    void returningDaemonIsNotSentTheLastChoice()
    {
        App app(sock(), ini());
        {
            FakeDaemon daemon(sock());
            daemon.caps = kCapsCurves;
            app.state.start();
            QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
            app.controller.apply(builtinProfileId(Mode::Silent));
            QTRY_COMPARE_WITH_TIMEOUT(
                app.controller.activeId(), builtinProfileId(Mode::Silent), 3000);
        }
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 3000);
        QVERIFY(app.controller.activeId().isEmpty());

        FakeDaemon restarted(sock());
        restarted.caps = kCapsCurves;
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), builtinProfileId(Mode::Smart), 3000);
        QCOMPARE(restarted.writes(), QStringList());
    }

    void customProfilesAreToldApartByTheirId()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        daemon.runProfile(day, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), day, 3000);
        QCOMPARE(app.controller.activeName(), QStringLiteral("Day"));

        daemon.runProfile(night, defaultFanCurves());
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), night, 3000);
        QCOMPARE(app.controller.activeName(), QStringLiteral("Night"));
        QVERIFY(!app.controller.isActiveUnknown());
        QCOMPARE(daemon.writes(), QStringList());
    }

    void outdatedDriverCannotSwitch_data()
    {
        QTest::addColumn<QString>("caps");
        QTest::newRow("version 3")
            << QStringLiteral("OK version=3 modes=0,1,2,3,4,5 persist=1 curves=1 rpm=1");
        QTest::newRow("no CAPS") << QStringLiteral("ERR unknown command");
        QTest::newRow("garbled") << QStringLiteral("OK vers");
    }

    void outdatedDriverCannotSwitch()
    {
        QFETCH(QString, caps);
        FakeDaemon daemon(sock());
        daemon.caps = caps;
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.state.health().health, Health::DriverOutdated, 3000);

        // It can still be watched
        QVERIFY(app.state.isConnected());
        QCOMPARE(app.controller.activeName(), QStringLiteral("Smart"));

        const QVector<Profile> profiles = app.store.profiles();
        for (const Profile &profile : profiles)
            QVERIFY(app.controller.cannotApplyReason(profile).contains(QLatin1String("update")));
        app.controller.apply(builtinProfileId(Mode::Silent));
        app.controller.apply(night);
        QCOMPARE(failed.size(), 2);
        QCOMPARE(daemon.writes(), QStringList());
    }

    void customModeOfAnOutdatedDriverCannotBeAdded()
    {
        FakeDaemon daemon(sock());
        daemon.caps = QStringLiteral("OK version=3 modes=0,1,2,3,4,5 persist=1 curves=1 rpm=1");
        daemon.handler = [](const QString &command) {
            return command == QLatin1String("STATUS") ? QStringLiteral("OK mode=3 temp=50")
                                                      : QString();
        };
        App app(sock(), ini());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.isActiveUnknown(), 3000);
        QVERIFY(!app.controller.canAddActive());
        QVERIFY(!daemon.commands.contains(QStringLiteral("GETPROFILE")));
    }

    void updatedDriverIsRecognisedEvenIfItsRestartWasMissed()
    {
        FakeDaemon daemon(sock());
        App app(sock(), ini());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.state.health().health, Health::DriverOutdated, 3000);

        daemon.caps = kCapsCurves;
        daemon.restart();
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.state.health().health, Health::Healthy, 3000);
        QVERIFY(app.controller.cannotApplyReason(*app.store.profile(builtinProfileId(Mode::Silent)))
                .isEmpty());
    }

    void otherBuildIsRecognisedEvenIfTheRestartWasMissed_data()
    {
        QTest::addColumn<QString>("caps");
        QTest::addColumn<Health>("health");
        QTest::newRow("without curves")
            << QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=0")
            << Health::Healthy;
        QTest::newRow("version 3")
            << QStringLiteral("OK version=3 curves=1") << Health::DriverOutdated;
        QTest::newRow("no CAPS") << QStringLiteral("ERR unknown command") << Health::DriverOutdated;
    }

    void otherBuildIsRecognisedEvenIfTheRestartWasMissed()
    {
        QFETCH(QString, caps);
        QFETCH(Health, health);
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        QSignalSpy failed(&app.state, &DriverState::pollFailed);

        daemon.caps = caps;
        daemon.restart();
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.caps() == parseCaps(caps), 3000);
        QCOMPARE(app.state.health().health, health);
        QCOMPARE(failed.size(), 0);
    }

    void capsAreReadOncePerDaemon_data()
    {
        QTest::addColumn<QString>("caps");
        QTest::newRow("curves") << kCapsCurves;
        QTest::newRow("no curves") << QStringLiteral("OK version=4 curves=0");
        QTest::newRow("no CAPS") << QStringLiteral("ERR unknown command");
    }

    void capsAreReadOncePerDaemon()
    {
        QFETCH(QString, caps);
        FakeDaemon daemon(sock());
        daemon.caps = caps;
        App app(sock(), ini());
        app.state.start();
        for (int expected = 1; expected <= 2; ++expected) {
            for (int i = 0; i < 4; ++i)
                QVERIFY(poll(app));
            QCOMPARE(daemon.commands.count(QStringLiteral("CAPS")), expected);
            daemon.restart();
        }
    }

    void refusalForLackOfCurvesReadsTheCapsAgain()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.caps().curves, 3000);

        daemon.caps = QStringLiteral("OK version=4 curves=0");
        daemon.handler = [](const QString &command) {
            return command.startsWith(QLatin1String("PROFILE "))
                ? QStringLiteral("ERR curves unsupported")
                : QString();
        };
        app.controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.caps().curves, 3000);
    }

    void failingToAskForCapsIsNotAnOldDriver()
    {
        // Answers STATUS, then hangs or goes away when asked for CAPS
        FakeDaemon daemon(sock());
        daemon.handler = [&daemon](const QString &command) {
            daemon.silent = command == QLatin1String("STATUS");
            return QString();
        };
        App app(sock(), ini(), 150ms);
        QSignalSpy failed(&app.state, &DriverState::pollFailed);
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(app.state.health().health, Health::NotResponding);
        QVERIFY(!app.state.isConnected());
    }

    void unknownProfileCanBeAdded()
    {
        const QString id = QStringLiteral("from-ctl");
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.runProfile(id, louderCurves());
        App app(sock(), ini());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.canAddActive(), 3000);
        QCOMPARE(app.controller.activeName(), QStringLiteral("Unknown custom profile"));

        QSignalSpy added(&app.controller, &ProfileController::activeAdded);
        app.controller.addActive();
        app.controller.addActive(); // a double click
        QTRY_COMPARE_WITH_TIMEOUT(added.size(), 1, 3000);
        QCOMPARE(added.first().at(0).toString(), id);
        QCOMPARE(*app.store.profile(id)->curves, louderCurves());
        QVERIFY(!app.controller.isActiveUnknown());
        QCOMPARE(app.controller.activeId(), id);
        QCOMPARE(app.controller.activeName(), app.store.profile(id)->name);
        QVERIFY(!app.controller.curvesDiffer());

        // A second one gets a name of its own
        daemon.runProfile(QStringLiteral("other"), defaultFanCurves());
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.canAddActive(), 3000);
        app.controller.addActive();
        QTRY_COMPARE_WITH_TIMEOUT(added.size(), 2, 3000);
        QVERIFY(app.store.profile(QStringLiteral("other"))->name != app.store.profile(id)->name);
        QCOMPARE(daemon.writes(), QStringList());
    }

    void addingFailsWithAReason_data()
    {
        QTest::addColumn<QString>("status");
        QTest::addColumn<QString>("stored");
        QTest::addColumn<QString>("reason");
        const QString good = QStringLiteral(" radiator=30:25,40:35,50:45,60:60,70:75,75:85,80:100"
                                            " waterblock=30:30,40:40,50:50,60:60,70:75,75:85,80:100"
                                            " pump=30:60,40:70,50:75,60:85,70:100,75:100,80:100");
        const QString status = QStringLiteral("OK mode=3 temp=50 profile=a");
        QTest::newRow("changed meanwhile")
            << status << QStringLiteral("OK id=b") + good << QStringLiteral("changed");
        QTest::newRow("refused") << status << QStringLiteral("ERR no profile configured")
                                 << QStringLiteral("no profile configured");
        QTest::newRow("garbled") << status << QStringLiteral("OK id=a radiator=30:25")
                                 << QStringLiteral("unexpected");
        QTest::newRow("unsafe curves")
            << status
            << (QStringLiteral("OK id=a") + good)
                   .replace(QLatin1String("30:60"), QLatin1String("30:10"))
            << QStringLiteral("Pump");
        QTest::newRow("unusable ID")
            << QStringLiteral("OK mode=3 temp=50 profile=builtin:5")
            << QStringLiteral("OK id=builtin:5") + good << QStringLiteral("ID");
    }

    void addingFailsWithAReason()
    {
        QFETCH(QString, status);
        QFETCH(QString, stored);
        QFETCH(QString, reason);
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [&](const QString &command) {
            return command == QLatin1String("STATUS")    ? status
                : command == QLatin1String("GETPROFILE") ? stored
                                                         : QString();
        };
        App app(sock(), ini());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.canAddActive(), 3000);

        QSignalSpy failed(&app.controller, &ProfileController::addFailed);
        app.controller.addActive();
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QVERIFY2(failed.first().at(0).toString().contains(reason),
            qPrintable(failed.first().at(0).toString()));
        QCOMPARE(app.store.profiles().size(), 5);
        QVERIFY(app.controller.canAddActive()); // to try again
    }

    void differingCurvesAreReportedAndApplyIsLeftToTheUser()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.runProfile(id, louderCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);
        QCOMPARE(daemon.writes(), QStringList());

        app.controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.curvesDiffer(), 3000);
        QCOMPARE(daemon.curves, defaultFanCurves());
        QCOMPARE(daemon.writes().size(), 1);
    }

    void differenceFollowsTheSavedCopyAndTheActiveProfile()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        app.controller.apply(night);
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), night, 3000);
        QVERIFY(!app.controller.curvesDiffer());

        QSignalSpy changed(&app.controller, &ProfileController::stateChanged);
        app.store.updateCurves(night, louderCurves());
        QVERIFY(app.controller.curvesDiffer());
        QCOMPARE(changed.size(), 1);
        app.store.updateCurves(night, defaultFanCurves());
        QVERIFY(!app.controller.curvesDiffer());
        QCOMPARE(changed.size(), 2);

        // The same ID with other curves: STATUS looks the same as before
        daemon.runProfile(night, louderCurves());
        daemon.restart();
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);

        daemon.runProfile(day, defaultFanCurves());
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), day, 3000);
        QVERIFY(!app.controller.curvesDiffer());

        daemon.runProfile(night, louderCurves());
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);
        daemon.mode = 5;
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.curvesDiffer(), 3000);
    }

    void runningCurvesAreReadOnlyWhenTheyCanBeOthers()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        daemon.runProfile(night, defaultFanCurves());
        const auto readsAfterPolls = [&] {
            for (int i = 0; i < 4; ++i)
                [&] { QVERIFY(poll(app)); }();
            return daemon.commands.count(QStringLiteral("GETPROFILE"));
        };

        app.state.start();
        QCOMPARE(readsAfterPolls(), 1); // connected

        daemon.runProfile(day, defaultFanCurves());
        QCOMPARE(readsAfterPolls(), 2); // another one from outside

        daemon.runProfile(day, louderCurves());
        daemon.restart();
        QCOMPARE(readsAfterPolls(), 3);
        QVERIFY(app.controller.curvesDiffer());

        app.controller.apply(night); // what we sent is what runs
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(readsAfterPolls(), 3);

        // Away and back between our own choices
        daemon.mode = 5;
        QCOMPARE(readsAfterPolls(), 3);
        daemon.runProfile(night, louderCurves());
        QCOMPARE(readsAfterPolls(), 4);
        QVERIFY(app.controller.curvesDiffer());

        daemon.silent = true;
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 6000);
        daemon.silent = false;
        QCOMPARE(readsAfterPolls(), 5); // connected again, to the same process
    }

    void unansweredApplyIsFollowedByAComparison()
    {
        // It may have been carried out
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini(), 200ms);
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.runProfile(id, defaultFanCurves());
        app.state.start();
        QVERIFY(poll(app));
        app.store.updateCurves(id, louderCurves());
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);

        connect(&app.controller, &ProfileController::applyFailed, this, [&] {
            daemon.runProfile(id, louderCurves());
            daemon.silent = false;
        });
        daemon.silent = true;
        app.controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.curvesDiffer(), 3000);
        QVERIFY(app.state.isConnected());
    }

    void unreadableRunningCurvesAreNotCalledDifferent()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        daemon.runProfile(
            app.store.create(QStringLiteral("Night"), defaultFanCurves()), louderCurves());
        daemon.handler = [](const QString &command) {
            return command == QLatin1String("GETPROFILE") ? QStringLiteral("ERR nope") : QString();
        };
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.commands.contains(QStringLiteral("GETPROFILE")), 3000);
        QTest::qWait(50);
        QVERIFY(app.state.isConnected());
        QVERIFY(!app.controller.curvesDiffer());
    }

    void quietPollsDoNotAnnounceChanges()
    {
        // The tray rebuilds its menu on these, which would close it under the pointer
        FakeDaemon daemon(sock());
        App app(sock(), ini());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);

        QSignalSpy state(&app.controller, &ProfileController::stateChanged);
        QSignalSpy caps(&app.state, &DriverState::capsChanged);
        QSignalSpy health(&app.state, &DriverState::healthChanged);
        QSignalSpy status(&app.state, &DriverState::statusChanged);
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(status.size() > 0, 3000);
        QCOMPARE(state.size() + caps.size() + health.size(), 0);
    }

    void applyingCustomProfileIsOneRequest()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        QSignalSpy notSaved(&controller, &ProfileController::notSavedByDriver);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.commands.clear();
        controller.apply(id);
        QTRY_COMPARE_WITH_TIMEOUT(controller.activeId(), id, 3000);

        QCOMPARE(daemon.writes(),
            QStringList { QStringLiteral("PROFILE ") + id
                + QStringLiteral(" 30:25,40:35,50:45,60:60,70:75,75:85,80:100"
                                 " 30:30,40:40,50:50,60:60,70:75,75:85,80:100"
                                 " 30:60,40:70,50:75,60:85,70:100,75:100,80:100") });
        QCOMPARE(notSaved.size(), 0);
    }

    void refusedProfileKeepsThePreviousOne()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [](const QString &command) {
            return command.startsWith(QLatin1String("PROFILE"))
                ? QStringLiteral("ERR cooler not connected")
                : QString();
        };
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        const QString before = controller.activeId();
        controller.apply(store.create(QStringLiteral("Night"), defaultFanCurves()));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(failed.first().at(1).toString(), QStringLiteral("cooler not connected"));
        QCOMPARE(controller.activeId(), before);
        QVERIFY(!controller.isApplying());
    }

    void nothingIsAppliedWhileTheCoolerIsDisconnected()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [](const QString &command) {
            return command == QLatin1String("STATUS") ? QStringLiteral("OK mode=5 temp=50 aio=0")
                                                      : QString();
        };
        App app(sock(), ini());
        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        QCOMPARE(app.controller.activeName(), QStringLiteral("Smart"));

        app.controller.apply(builtinProfileId(Mode::Silent));
        QCOMPARE(failed.size(), 1);
        QVERIFY(failed.first().at(1).toString().contains(QLatin1String("cooler")));
        QCOMPARE(daemon.writes(), QStringList());

        daemon.handler = nullptr;
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.status()->coolerConnected, 3000);
        app.controller.apply(builtinProfileId(Mode::Silent));
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), builtinProfileId(Mode::Silent), 3000);
    }

    void unsavedChangeIsAppliedAndReported()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [&daemon](const QString &command) {
            if (command.startsWith(QLatin1String("PROFILE")))
                daemon.runProfile(command.section(QLatin1Char(' '), 1, 1), defaultFanCurves());
            else if (command == QLatin1String("MODE 0"))
                daemon.mode = 0;
            else
                return QString();
            return QStringLiteral("OK saved=0");
        };
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        QSignalSpy notSaved(&controller, &ProfileController::notSavedByDriver);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        controller.apply(id);
        QTRY_COMPARE_WITH_TIMEOUT(notSaved.size(), 1, 3000);
        QCOMPARE(notSaved.first().at(0).toString(), QStringLiteral("Night"));
        QCOMPARE(controller.activeId(), id);

        controller.apply(builtinProfileId(Mode::Silent));
        QTRY_COMPARE_WITH_TIMEOUT(notSaved.size(), 2, 3000);
        QCOMPARE(controller.activeId(), builtinProfileId(Mode::Silent));
        QCOMPARE(failed.size(), 0);
    }

    void customProfileIsRefusedWithoutDriverSupport()
    {
        FakeDaemon daemon(sock());
        daemon.caps = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=0");
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        controller.apply(store.create(QStringLiteral("Night"), defaultFanCurves()));
        QCOMPARE(failed.size(), 1);
        QVERIFY(!daemon.commands.join(QLatin1Char(' ')).contains(QLatin1String("PROFILE")));
    }

    void savingAppliesOnlyTheActiveProfile()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        daemon.runProfile(night, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), night, 3000);

        app.drafts.edit(night, louderCurves());
        app.drafts.edit(day, louderCurves());
        QTest::qWait(50);
        QCOMPARE(daemon.writes(), QStringList());

        QVERIFY(app.controller.save(day));
        QTest::qWait(50);
        QCOMPARE(daemon.writes(), QStringList());
        QCOMPARE(*app.store.profile(day)->curves, louderCurves());

        QVERIFY(app.controller.save(night));
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(daemon.writes(), QStringList { profileCommand(night, louderCurves()) });
        QCOMPARE(daemon.curves, louderCurves());
        QVERIFY(!app.controller.curvesDiffer());

        // Nothing left to save, nothing sent
        QVERIFY(app.controller.save(night));
        QTest::qWait(50);
        QCOMPARE(daemon.writes().size(), 1);
    }

    void applyingUsesTheSavedVersionUnlessAskedToSave()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        app.drafts.edit(id, louderCurves());

        app.controller.apply(id);
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(daemon.curves, defaultFanCurves());
        QVERIFY(app.drafts.has(id));

        app.controller.saveAndApply(id);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(daemon.curves, louderCurves());
        QVERIFY(!app.drafts.has(id));
        QCOMPARE(*app.store.profile(id)->curves, louderCurves());
    }

    void savedButNotAppliedIsReportedAndShowsAsADifference_data()
    {
        QTest::addColumn<QString>("change");
        QTest::addColumn<QString>("status");
        QTest::addColumn<QString>("caps");
        QTest::addColumn<QString>("reason");
        QTest::addColumn<bool>("sent");
        const QString active = QStringLiteral("OK mode=3 temp=50 profile=night");
        QTest::newRow("refused") << QStringLiteral("ERR cooler not connected") << active
                                 << kCapsCurves << QStringLiteral("cooler not connected") << true;
        QTest::newRow("cooler disconnected") << QStringLiteral("OK") << active + " aio=0"
                                             << kCapsCurves << QStringLiteral("cooler") << false;
        QTest::newRow("too old") << QStringLiteral("OK") << active
                                 << QStringLiteral("OK version=3 curves=1")
                                 << QStringLiteral("update") << false;
    }

    void savedButNotAppliedIsReportedAndShowsAsADifference()
    {
        QFETCH(QString, change);
        QFETCH(QString, status);
        QFETCH(QString, caps);
        QFETCH(QString, reason);
        QFETCH(bool, sent);
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini(), 200ms);
        const QString id = QStringLiteral("night");
        QVERIFY(app.store.add(id, QStringLiteral("Night"), defaultFanCurves()));
        daemon.runProfile(id, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        app.drafts.edit(id, louderCurves());
        daemon.handler = [&](const QString &command) {
            if (command == QLatin1String("STATUS"))
                return status;
            if (command == QLatin1String("CAPS"))
                return caps;
            return command.startsWith(QLatin1String("PROFILE ")) ? change : QString();
        };
        if (caps != kCapsCurves) {
            // An update restarts the daemon, which is when it is asked again
            daemon.silent = true;
            app.state.pollNow();
            QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 6000);
            daemon.silent = false;
        }
        QSignalSpy polled(&app.state, &DriverState::statusChanged);
        app.state.pollNow();
        QVERIFY(polled.wait(3000));

        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        QVERIFY(app.controller.save(id));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(failed[0][0].toString(), QStringLiteral("Night"));
        QVERIFY2(failed[0][1].toString().contains(reason), qPrintable(failed[0][1].toString()));
        QCOMPARE(failed[0][2].toBool(), true);
        QCOMPARE(daemon.writes().size(), sent ? 1 : 0);
        QVERIFY(!app.drafts.has(id));
        QCOMPARE(*app.store.profile(id)->curves, louderCurves());

        // Whatever was in the way, the difference shows once it is gone
        daemon.handler = nullptr;
        if (caps != kCapsCurves)
            daemon.restart();
        polled.clear();
        app.state.pollNow();
        QVERIFY(polled.wait(3000));
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);
        app.controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.curvesDiffer(), 3000);
        QCOMPARE(daemon.curves, louderCurves());
    }

    void savingWhileTheDriverIsGoneSaysItIsNotRunning()
    {
        auto daemon = std::make_unique<FakeDaemon>(sock());
        daemon->caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon->runProfile(id, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        app.drafts.edit(id, louderCurves());
        daemon.reset();
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 3000);

        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        QVERIFY(app.controller.save(id));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed[0][2].toBool(), true);

        daemon = std::make_unique<FakeDaemon>(sock());
        daemon->caps = kCapsCurves;
        daemon->runProfile(id, defaultFanCurves());
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.curvesDiffer(), 3000);
        QCOMPARE(daemon->writes(), QStringList());
    }

    void unwritableSettingsStopSaveAndApply()
    {
        if (geteuid() == 0)
            QSKIP("root can write anywhere");
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        app.drafts.edit(id, louderCurves());

        QFile::setPermissions(ini(), QFile::ReadOwner);
        app.controller.saveAndApply(id);
        const bool saved = app.controller.save(id);
        QFile::setPermissions(ini(), QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY(!saved);
        QVERIFY(app.drafts.has(id));
        QTest::qWait(50);
        QCOMPARE(daemon.writes(), QStringList());
    }

    void whatCannotBeAppliedIsNotSavedByApplying()
    {
        App app(sock() + QStringLiteral(".gone"), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.drafts.edit(id, louderCurves());
        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        app.controller.saveAndApply(id);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed[0][2].toBool(), false);
        QVERIFY(app.drafts.has(id));
    }

    void savingDuringAnApplyEndsWithTheSavedCurves()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QTRY_VERIFY_WITH_TIMEOUT(app.state.isConnected(), 3000);
        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);

        app.controller.apply(id);
        app.drafts.edit(id, louderCurves());
        QVERIFY(app.controller.save(id));
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(daemon.curves, louderCurves());

        // Another one takes over, so the saved one is none of the driver's business
        app.controller.apply(builtinProfileId(Mode::Silent));
        app.drafts.edit(id, defaultFanCurves());
        QVERIFY(app.controller.save(id));
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);
        QCOMPARE(daemon.mode, 0);
        QCOMPARE(daemon.writes().size(), 3);
        QCOMPARE(failed.size(), 0);
    }

    void draftOutlivesAChangeFromOutside()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.runProfile(id, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        app.drafts.edit(id, louderCurves());

        daemon.mode = 1;
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), builtinProfileId(Mode::Balance), 3000);
        QCOMPARE(app.drafts.curves(id), louderCurves());
        QVERIFY(app.controller.save(id));
        QTest::qWait(50);
        QCOMPARE(daemon.writes(), QStringList());
    }

    void activeProfileCannotBeDeleted()
    {
        auto daemon = std::make_unique<FakeDaemon>(sock());
        daemon->caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        QVERIFY(!app.controller.canDelete(builtinProfileId(Mode::Smart)));
        daemon->runProfile(id, defaultFanCurves());
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        QVERIFY(!app.controller.canDelete(id));

        app.controller.apply(builtinProfileId(Mode::Smart));
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.canDelete(id), 3000);
        app.controller.apply(id);
        QVERIFY(!app.controller.canDelete(id)); // On its way already
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.isApplying(), 3000);

        // The driver will come back with it
        daemon.reset();
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 3000);
        QVERIFY(!app.controller.canDelete(id));
    }

    void nothingIsDeletedBeforeTheActiveProfileIsKnown()
    {
        App app(sock() + QStringLiteral(".gone"), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        QVERIFY(!app.controller.canDelete(id));
        app.state.start();
        QTRY_COMPARE_WITH_TIMEOUT(app.state.health().health, Health::NotRunning, 3000);
        QVERIFY(!app.controller.canDelete(id)); // It may start with this one

        app.state.setUnitState(UnitState::NotInstalled);
        QVERIFY(app.controller.canDelete(id)); // There is nothing that could be running it
        app.state.setUnitState(UnitState::Inactive);
        QVERIFY(!app.controller.canDelete(id));
    }

    void choiceTheDriverWillForgetIsKnownForAsLongAsThatIsTrue_data()
    {
        QTest::addColumn<QString>("end");
        for (const char *end : { "saved later", "restarted", "changed elsewhere" })
            QTest::newRow(end) << QString::fromLatin1(end);
    }

    void choiceTheDriverWillForgetIsKnownForAsLongAsThatIsTrue()
    {
        QFETCH(QString, end);
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        QString refusal;
        daemon.handler = [&](const QString &command) {
            if (!command.startsWith(QLatin1String("PROFILE ")))
                return QString();
            if (refusal.isEmpty())
                daemon.runProfile(command.section(QLatin1Char(' '), 1, 1), defaultFanCurves());
            return refusal.isEmpty() ? QStringLiteral("OK saved=0") : refusal;
        };
        App app(sock(), ini(), 200ms);
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QVERIFY(poll(app));
        QCOMPARE(app.controller.unsavedByDriver(), QString());
        app.controller.apply(id);
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.unsavedByDriver(), QStringLiteral("Night"), 3000);

        // None of this changes it
        app.store.rename(id, QStringLiteral("Late"));
        const QString other = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        app.controller.dismissFailure();
        refusal = QStringLiteral("ERR cooler not connected");
        app.controller.apply(other);
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.failure(), 3000);
        QVERIFY(poll(app));
        daemon.silent = true;
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.state.isConnected(), 6000);
        daemon.silent = false;
        QVERIFY(poll(app)); // Still the same process
        QCOMPARE(app.controller.unsavedByDriver(), QStringLiteral("Late"));

        daemon.handler = nullptr;
        if (end == QLatin1String("saved later"))
            app.controller.apply(id);
        else if (end == QLatin1String("restarted"))
            daemon.restart();
        else
            daemon.mode = 1;
        app.state.pollNow();
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.unsavedByDriver(), QString(), 3000);
    }

    void failureEndsWithItsReason_data()
    {
        QTest::addColumn<bool>("active");
        QTest::addColumn<bool>("known");
        QTest::newRow("active, known before") << true << true;
        QTest::newRow("active, found out by trying") << true << false;
        QTest::newRow("another one, known before") << false << true;
        QTest::newRow("another one, found out by trying") << false << false;
    }

    void failureEndsWithItsReason()
    {
        QFETCH(bool, active);
        QFETCH(bool, known);
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini());
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        if (active)
            daemon.runProfile(id, defaultFanCurves());
        bool gone = false;
        daemon.handler = [&](const QString &command) {
            if (command == QLatin1String("STATUS") && gone)
                return (active ? QStringLiteral("OK mode=3 temp=50 aio=0 profile=") + id
                               : QStringLiteral("OK mode=5 temp=50 aio=0"));
            return gone && command.startsWith(QLatin1String("PROFILE "))
                ? QStringLiteral("ERR cooler not connected")
                : QString();
        };
        app.state.start();
        QVERIFY(poll(app));

        gone = true;
        if (known)
            QVERIFY(poll(app));
        if (active) {
            app.drafts.edit(id, louderCurves());
            QVERIFY(app.controller.save(id));
        }
        else {
            app.controller.apply(id);
        }
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.failure(), 3000);
        QCOMPARE(app.controller.failure()->profileName, QStringLiteral("Night"));
        QCOMPARE(app.controller.failure()->justSaved, active);
        QVERIFY(app.controller.failure()->reason.contains(QLatin1String("cooler")));
        for (int i = 0; i < 3; ++i)
            QVERIFY(poll(app));
        QVERIFY(app.controller.failure());

        // What is left then is that other curves run than the saved ones
        QSignalSpy changed(&app.controller, &ProfileController::stateChanged);
        gone = false;
        QVERIFY(poll(app));
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.failure(), 3000);
        QVERIFY(changed.size() > 0);
        QCOMPARE(app.controller.curvesDiffer(), active);
    }

    void failureOutlivesOtherActionsOnlyWhileTheActiveProfileIsAffected()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [](const QString &command) {
            // A passing fault: STATUS never says aio=0
            return command.startsWith(QLatin1String("PROFILE "))
                ? QStringLiteral("ERR cooler not connected")
                : QString();
        };
        App app(sock(), ini());
        const QString night = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = app.store.create(QStringLiteral("Day"), defaultFanCurves());
        daemon.runProfile(night, defaultFanCurves());
        app.state.start();
        QVERIFY(poll(app));

        app.controller.apply(day);
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.failure(), 3000);
        QVERIFY(poll(app));
        QVERIFY(app.controller.failure()); // Nobody would have seen it
        app.controller.dismissFailure();
        QVERIFY(!app.controller.failure());

        app.drafts.edit(night, louderCurves());
        QVERIFY(app.controller.save(night));
        QTRY_VERIFY_WITH_TIMEOUT(app.controller.failure(), 3000);
        QVERIFY(poll(app));
        app.controller.dismissFailure();
        QVERIFY(app.controller.failure());

        // Until the saved curves run, however that came about
        daemon.runProfile(night, louderCurves());
        daemon.restart();
        app.state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(!app.controller.failure(), 3000);
    }

    void unansweredApplyThatWorkedIsNoFailure()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        App app(sock(), ini(), 200ms);
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.state.start();
        QVERIFY(poll(app));
        connect(&app.controller, &ProfileController::applyFailed, this, [&] {
            daemon.runProfile(id, defaultFanCurves());
            daemon.silent = false;
        });
        QSignalSpy failed(&app.controller, &ProfileController::applyFailed);
        daemon.silent = true;
        app.controller.apply(id);
        QVERIFY(failed.wait(3000));
        QTRY_COMPARE_WITH_TIMEOUT(app.controller.activeId(), id, 3000);
        QVERIFY(!app.controller.failure());
    }
};

QTEST_GUILESS_MAIN(TestDriver)
#include "tst_driver.moc"

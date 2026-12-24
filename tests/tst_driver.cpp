// DriverClient, DriverState and ProfileController against an in-process fake of
// the daemon's one-command-per-connection behaviour.

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"

#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

#include <functional>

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
            return QStringLiteral("OK mode=%1 temp=50").arg(mode);
        if (command == QLatin1String("CAPS"))
            return caps;
        if (command.startsWith(QLatin1String("MODE "))) {
            const_cast<FakeDaemon *>(this)->mode = command.mid(5).toInt();
            return QStringLiteral("OK");
        }
        if (command.startsWith(QLatin1String("PROFILE "))) {
            const_cast<FakeDaemon *>(this)->mode = 3;
            return QStringLiteral("OK");
        }
        return QStringLiteral("ERR unknown command");
    }

    void stop() { m_server.close(); }

    QStringList commands;
    QString caps = QStringLiteral("ERR unknown command");
    std::function<QString(const QString &)> handler;
    int mode = 5;
    int active = 0;
    int maxActive = 0;
    bool silent = false;

private:
    QLocalServer m_server;
};

const auto kCapsCurves = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=1 rpm=0");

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
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);
        QVERIFY(state.isConnected());
        QVERIFY(state.caps().curves);
        QCOMPARE(state.status()->temperature, 50);
    }

    void stateFromOldDaemonIsVersionOne()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        DriverState state(&client);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);
        QCOMPARE(state.caps().version, 1);
        QVERIFY(!state.caps().persist);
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

    void firstConnectAdoptsDaemonMode()
    {
        FakeDaemon daemon(sock());
        daemon.mode = 2;
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);
        QCOMPARE(store.activeId(), builtinProfileId(Mode::Game));
        QVERIFY(!controller.changedExternally());
        QVERIFY(!daemon.commands.contains(QStringLiteral("MODE 2")));
    }

    void oldDaemonGetsSavedProfileBack()
    {
        FakeDaemon daemon(sock());
        daemon.mode = 5;
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        store.setActiveId(builtinProfileId(Mode::Silent));
        ProfileController controller(&state, &store);
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(daemon.commands.contains(QStringLiteral("MODE 0")), 3000);
    }

    void persistingDaemonIsNotOverridden()
    {
        FakeDaemon daemon(sock());
        daemon.caps = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=0");
        daemon.mode = 5;
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        store.setActiveId(builtinProfileId(Mode::Silent));
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);
        QCOMPARE(store.activeId(), builtinProfileId(Mode::Smart));
        QVERIFY(!daemon.commands.contains(QStringLiteral("MODE 0")));
    }

    void outsideChangeIsShownNotFought()
    {
        FakeDaemon daemon(sock());
        daemon.caps = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=0");
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);

        daemon.commands.clear();
        daemon.mode = 1; // as if coreliquidctl had switched it
        state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(controller.changedExternally(), 3000);
        QCOMPARE(store.activeId(), builtinProfileId(Mode::Balance));
        QVERIFY(!daemon.commands.join(QLatin1Char(' ')).contains(QLatin1String("MODE")));
    }

    void applyingCustomProfileIsOneRequest()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        QSignalSpy notSaved(&controller, &ProfileController::notSavedByDriver);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);

        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.commands.clear();
        controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(store.activeId() == id, 3000);

        QStringList writes;
        for (const QString &command : std::as_const(daemon.commands)) {
            if (command != QLatin1String("STATUS"))
                writes << command;
        }
        QCOMPARE(writes,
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
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);

        const QString before = store.activeId();
        controller.apply(store.create(QStringLiteral("Night"), defaultFanCurves()));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(failed.first().at(1).toString(), QStringLiteral("cooler not connected"));
        QCOMPARE(store.activeId(), before);
        QVERIFY(!controller.isApplying());
    }

    void unsavedChangeIsAppliedAndReported()
    {
        FakeDaemon daemon(sock());
        daemon.caps = kCapsCurves;
        daemon.handler = [&daemon](const QString &command) {
            if (command.startsWith(QLatin1String("PROFILE")))
                daemon.mode = 3;
            else if (command == QLatin1String("MODE 0"))
                daemon.mode = 0;
            else
                return QString();
            return QStringLiteral("OK saved=0");
        };
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        QSignalSpy notSaved(&controller, &ProfileController::notSavedByDriver);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);

        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        controller.apply(id);
        QTRY_COMPARE_WITH_TIMEOUT(notSaved.size(), 1, 3000);
        QCOMPARE(notSaved.first().at(0).toString(), QStringLiteral("Night"));
        QCOMPARE(store.activeId(), id);

        controller.apply(builtinProfileId(Mode::Silent));
        QTRY_COMPARE_WITH_TIMEOUT(notSaved.size(), 2, 3000);
        QCOMPARE(store.activeId(), builtinProfileId(Mode::Silent));
        QCOMPARE(failed.size(), 0);
    }

    void customProfileIsRefusedWithoutDriverSupport()
    {
        FakeDaemon daemon(sock());
        DriverClient client(sock());
        DriverState state(&client);
        ProfileStore store(ini());
        ProfileController controller(&state, &store);
        QSignalSpy reconnected(&state, &DriverState::reconnected);
        QSignalSpy failed(&controller, &ProfileController::applyFailed);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected.size(), 1, 3000);

        controller.apply(store.create(QStringLiteral("Night"), defaultFanCurves()));
        QCOMPARE(failed.size(), 1);
        QVERIFY(!daemon.commands.join(QLatin1Char(' ')).contains(QLatin1String("PROFILE")));
    }
};

QTEST_GUILESS_MAIN(TestDriver)
#include "tst_driver.moc"

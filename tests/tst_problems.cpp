// What is wrong with the cooling, and when it is announced.

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"

#include <QEventLoop>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>

using namespace coreliquid;
using namespace std::chrono_literals;

namespace {

using Problems = QVector<Problem>;

/// Answers STATUS with whatever the test says, and CAPS like today's daemon.
class FakeDaemon : public QObject {
public:
    FakeDaemon(const QString &path, const QByteArray &firstStatus)
        : status(firstStatus)
    {
        QLocalServer::removeServer(path);
        m_server.listen(path);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            QLocalSocket *client = m_server.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, this, [this, client] {
                if (silent)
                    return;
                client->write(client->readAll() == "CAPS\n" ? "OK version=4 curves=1" : status);
                client->write("\n");
                client->disconnectFromServer();
            });
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        });
    }

    QByteArray status;
    bool silent = false; ///< Takes requests and never answers

private:
    QLocalServer m_server;
};

/// Polled only by hand. Readings count as separate ones after 60 ms, and the driver as lost
/// after 200 ms.
struct Watch {
    explicit Watch(const QString &path)
        : client(path, 50ms)
    {
    }

    bool poll()
    {
        QEventLoop loop;
        bool done = false;
        const auto finish = [&] {
            done = true;
            loop.quit();
        };
        // Queued, so that everything else has seen the outcome too
        QObject::connect(&state, &DriverState::statusChanged, &loop, finish, Qt::QueuedConnection);
        QObject::connect(&state, &DriverState::pollFailed, &loop, finish, Qt::QueuedConnection);
        QTimer::singleShot(3s, &loop, &QEventLoop::quit);
        state.pollNow();
        loop.exec();
        return done;
    }
    /// The next reading, one cycle of the daemon later.
    bool pollLater()
    {
        QTest::qWait(80);
        return poll();
    }
    bool pumpStopped() const { return monitor.current().contains(Problem::PumpStopped); }

    DriverClient client;
    DriverState state { &client, { 1h, 1h, 1h } };
    ProblemMonitor monitor { &state, { .betweenReadings = 60ms, .untilLost = 200ms } };
    QSignalSpy occurred { &monitor, &ProblemMonitor::occurred };
    QSignalSpy lost { &monitor, &ProblemMonitor::driverLost };
    QSignalSpy failed { &state, &DriverState::pollFailed };
};

QByteArray statusWithPump(int speed)
{
    return "OK mode=5 temp=50 aio=1 sensor=1 pump=" + QByteArray::number(speed)
        + " fan1=0 fan2=0 fan3=0 wbfan=0";
}

} // namespace

class TestProblems : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    QString sock() const { return m_dir.filePath(QStringLiteral("s.sock")); }

private slots:
    void aStatusShowsWhatIsWrong()
    {
        DriverStatus status;
        QCOMPARE(problemsIn(status), Problems());
        status.coolerConnected = false;
        QCOMPARE(problemsIn(status), Problems { Problem::CoolerDisconnected });
        status.sensorWorking = false;
        QCOMPARE(
            problemsIn(status), (Problems { Problem::CoolerDisconnected, Problem::SensorFailed }));
        status.coolerConnected = true;
        QCOMPARE(problemsIn(status), Problems { Problem::SensorFailed });
    }

    void everyProblemExplainsItself()
    {
        for (Problem problem :
            { Problem::PumpStopped, Problem::CoolerDisconnected, Problem::SensorFailed }) {
            QVERIFY(!describeProblem(problem).title.isEmpty());
            QVERIFY(!describeProblem(problem).message.isEmpty());
        }
    }

    void eachOccurrenceIsAnnouncedOnce()
    {
        DriverClient client(sock());
        DriverState state(&client);
        ProblemMonitor monitor(&state);
        QSignalSpy occurred(&monitor, &ProblemMonitor::occurred);
        QSignalSpy changed(&monitor, &ProblemMonitor::changed);
        QSignalSpy answered(&state, &DriverState::statusChanged);
        QSignalSpy failed(&state, &DriverState::pollFailed);
        const auto poll = [&](QSignalSpy &outcome) {
            const qsizetype before = outcome.size();
            state.pollNow();
            QTRY_VERIFY_WITH_TIMEOUT(outcome.size() > before, 3000);
        };
        const Problems disconnected { Problem::CoolerDisconnected };

        auto daemon = std::make_unique<FakeDaemon>(sock(), "OK mode=5 temp=50 aio=0");
        poll(answered);
        poll(answered);
        QCOMPARE(monitor.current(), disconnected);
        QCOMPARE(occurred.size(), 1);
        QCOMPARE(changed.size(), 1);

        // Nothing is known without the driver, but the same problem isn't news afterwards
        daemon.reset();
        poll(failed);
        QCOMPARE(monitor.current(), Problems());
        daemon = std::make_unique<FakeDaemon>(sock(), "OK mode=5 temp=50 aio=0");
        poll(answered);
        QCOMPARE(monitor.current(), disconnected);
        QCOMPARE(occurred.size(), 1);

        daemon->status = "OK mode=5 temp=50 aio=1";
        poll(answered);
        QCOMPARE(monitor.current(), Problems());
        daemon->status = "OK mode=5 temp=50 aio=0";
        poll(answered);
        QCOMPARE(monitor.current(), disconnected);
        QCOMPARE(occurred.size(), 2);

        // A second problem is news, the one that is already there isn't
        daemon->status = "OK mode=5 temp=0 aio=0 sensor=0";
        poll(answered);
        poll(answered);
        QCOMPARE(
            monitor.current(), (Problems { Problem::CoolerDisconnected, Problem::SensorFailed }));
        QCOMPARE(occurred.size(), 3);
        QCOMPARE(occurred.last().first().value<Problem>(), Problem::SensorFailed);
        daemon->status = "OK mode=5 temp=0 aio=1 sensor=0";
        poll(answered);
        QCOMPARE(monitor.current(), Problems { Problem::SensorFailed });
        QCOMPARE(occurred.size(), 3);
    }

    void threeReadingsInARowMeanThePumpStopped()
    {
        FakeDaemon daemon(sock(), statusWithPump(0));
        Watch watch(sock());
        QVERIFY(watch.poll());
        QVERIFY(watch.pollLater());
        QVERIFY(!watch.pumpStopped());
        QVERIFY(watch.pollLater());
        QCOMPARE(watch.monitor.current(), Problems { Problem::PumpStopped });
        QVERIFY(watch.pollLater());
        QCOMPARE(watch.occurred.size(), 1);
        QCOMPARE(watch.occurred.first().first().value<Problem>(), Problem::PumpStopped);

        daemon.status = statusWithPump(1700);
        QVERIFY(watch.poll()); // good news needs no patience
        QVERIFY(!watch.pumpStopped());

        daemon.status = statusWithPump(0);
        for (int i = 0; i < 3; ++i)
            QVERIFY(watch.pollLater());
        QVERIFY(watch.pumpStopped());
        QCOMPARE(watch.occurred.size(), 2);
    }

    void pollsInQuickSuccessionAreOneReading()
    {
        FakeDaemon daemon(sock(), statusWithPump(0));
        Watch watch(sock());
        for (int i = 0; i < 6; ++i)
            QVERIFY(watch.poll());
        QVERIFY(!watch.pumpStopped());
        QVERIFY(watch.pollLater());
        QVERIFY(!watch.pumpStopped());
        QVERIFY(watch.pollLater());
        QVERIFY(watch.pumpStopped());
    }

    void anythingInBetweenStartsTheCountAgain_data()
    {
        QTest::addColumn<QByteArray>("between");
        QTest::newRow("a speed") << statusWithPump(900);
        QTest::newRow("no speeds") << QByteArray("OK mode=5 temp=50 aio=1 sensor=1");
        QTest::newRow("no cooler") << QByteArray("OK mode=5 temp=50 aio=0 sensor=1");
        QTest::newRow("no driver") << QByteArray();
    }

    void anythingInBetweenStartsTheCountAgain()
    {
        QFETCH(QByteArray, between);
        FakeDaemon daemon(sock(), statusWithPump(0));
        Watch watch(sock());
        QVERIFY(watch.poll());
        QVERIFY(watch.pollLater());
        daemon.status = between;
        daemon.silent = between.isEmpty();
        QVERIFY(watch.pollLater());
        daemon.status = statusWithPump(0);
        daemon.silent = false;
        QVERIFY(watch.pollLater());
        QVERIFY(watch.pollLater());
        QVERIFY(!watch.pumpStopped());
        QVERIFY(watch.pollLater());
        QVERIFY(watch.pumpStopped());
    }

    void stoppedPumpIsNotNewsAfterADriverRestart()
    {
        auto daemon = std::make_unique<FakeDaemon>(sock(), statusWithPump(0));
        Watch watch(sock());
        for (int i = 0; i < 3; ++i)
            QVERIFY(watch.pollLater());
        QVERIFY(watch.pumpStopped());
        daemon.reset();
        QVERIFY(watch.poll());
        QVERIFY(!watch.pumpStopped());

        // At first the daemon has no speeds
        daemon = std::make_unique<FakeDaemon>(sock(), "OK mode=5 temp=50 aio=1 sensor=1");
        QVERIFY(watch.poll());
        daemon->status = statusWithPump(0);
        for (int i = 0; i < 3; ++i)
            QVERIFY(watch.pollLater());
        QVERIFY(watch.pumpStopped());
        QCOMPARE(watch.occurred.size(), 1);
    }

    void stoppedFansAreNoProblem()
    {
        FakeDaemon daemon(sock(), "OK mode=5 temp=50 pump=1700 fan1=0 fan2=0 fan3=0 wbfan=0");
        Watch watch(sock());
        for (int i = 0; i < 4; ++i)
            QVERIFY(watch.pollLater());
        QCOMPARE(watch.monitor.current(), Problems());
    }

    void driverIsLostOnlyAfterAWhileAndOnce()
    {
        Watch watch(sock());
        // It may just not have started yet, whether at login or after an update
        QVERIFY(watch.poll());
        QVERIFY(watch.poll());
        QCOMPARE(watch.lost.size(), 0);
        QTest::qWait(250);
        QCOMPARE(watch.lost.size(), 0); // nobody has asked since
        QVERIFY(watch.poll());
        QCOMPARE(watch.lost.size(), 1);

        // Stopped, crashed or hanging, it is gone all the same
        watch.state.setUnitState(UnitState::Failed);
        QVERIFY(watch.poll());
        FakeDaemon daemon(sock(), statusWithPump(1700));
        daemon.silent = true;
        QTest::qWait(250);
        QVERIFY(watch.poll());
        QCOMPARE(watch.state.health().health, Health::NotResponding);
        QCOMPARE(watch.lost.size(), 1);

        daemon.silent = false;
        QVERIFY(watch.poll());
        daemon.silent = true;
        QVERIFY(watch.poll());
        QCOMPARE(watch.lost.size(), 1);
        QTest::qWait(250);
        QVERIFY(watch.poll());
        QCOMPARE(watch.lost.size(), 2);
    }

    void shortRestartsAreNeverALoss()
    {
        Watch watch(sock());
        for (int i = 0; i < 4; ++i) {
            FakeDaemon daemon(sock(), statusWithPump(1700));
            QVERIFY(watch.pollLater());
            daemon.silent = true;
            QVERIFY(watch.pollLater());
        }
        QCOMPARE(watch.failed.size(), 4);
        QCOMPARE(watch.lost.size(), 0);
    }

    void unfinishedSetupIsNotALoss()
    {
        Watch watch(sock());
        watch.state.setUnitState(UnitState::NotInstalled);
        QVERIFY(watch.poll());
        QTest::qWait(250);
        QVERIFY(watch.poll());
        QCOMPARE(watch.state.health().health, Health::NotInstalled);
        QCOMPARE(watch.lost.size(), 0);
    }

    void whatCountsAsALostDriver()
    {
        for (Health health : { Health::NotRunning, Health::ServiceFailed, Health::StaleSocket,
                 Health::NotResponding, Health::ProtocolError, Health::SocketRestricted })
            QVERIFY(isDriverLost(health));
        for (Health health :
            { Health::Connecting, Health::Healthy, Health::DriverOutdated, Health::NotInstalled,
                Health::GroupMissing, Health::NotInGroup, Health::NeedsRelogin })
            QVERIFY(!isDriverLost(health));
    }
};

QTEST_GUILESS_MAIN(TestProblems)
#include "tst_problems.moc"

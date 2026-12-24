// What is wrong with the cooling, and when it is announced.

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace coreliquid;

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
                client->write(client->readAll() == "CAPS\n" ? "OK version=4 curves=1" : status);
                client->write("\n");
                client->disconnectFromServer();
            });
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        });
    }

    QByteArray status;

private:
    QLocalServer m_server;
};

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
        for (Problem problem : { Problem::CoolerDisconnected, Problem::SensorFailed }) {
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
};

QTEST_GUILESS_MAIN(TestProblems)
#include "tst_problems.moc"

// Waiting for the tray at login, on a private D-Bus session.

#include "core/Session.h"

#include <QDBusConnection>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

using namespace coreliquid;
using namespace std::chrono_literals;

class TestSession : public QObject {
    Q_OBJECT

    const QString kTray = QStringLiteral("org.kde.StatusNotifierWatcher");
    QProcess m_bus;
    QString m_address;

    /// How long that took, in milliseconds.
    static qint64 wait(QEventLoop &loop, std::chrono::milliseconds limit)
    {
        QElapsedTimer timer;
        timer.start();
        waitForTray(loop, limit);
        return timer.elapsed();
    }

private slots:
    void initTestCase()
    {
        // The real session must never be asked, let alone get a second tray
        const QString program = QStandardPaths::findExecutable(QStringLiteral("dbus-daemon"));
        if (program.isEmpty())
            QSKIP("needs dbus-daemon");
        m_bus.start(program,
            { QStringLiteral("--session"), QStringLiteral("--nofork"),
                QStringLiteral("--print-address") });
        QVERIFY(m_bus.waitForReadyRead(3000));
        m_address = QString::fromLatin1(m_bus.readLine()).trimmed();
        qputenv("DBUS_SESSION_BUS_ADDRESS", m_address.toLatin1());
        QVERIFY(QDBusConnection::sessionBus().isConnected());
    }

    void cleanupTestCase()
    {
        m_bus.terminate();
        m_bus.waitForFinished(3000);
    }

    void trayThatIsThereNeedsNoWait()
    {
        QDBusConnection panel = QDBusConnection::connectToBus(m_address, QStringLiteral("a"));
        QVERIFY(panel.registerService(kTray));
        QEventLoop loop;
        QVERIFY(wait(loop, 3s) < 500);
        QVERIFY(panel.unregisterService(kTray));
    }

    void trayMayComeLate()
    {
        QDBusConnection panel = QDBusConnection::connectToBus(m_address, QStringLiteral("b"));
        QTimer::singleShot(200, this, [&] { QVERIFY(panel.registerService(kTray)); });
        QEventLoop loop;
        const qint64 took = wait(loop, 3s);
        QVERIFY2(took >= 190 && took < 1500, qPrintable(QString::number(took)));
        QVERIFY(panel.unregisterService(kTray));
    }

    void waitEndsWithoutATray()
    {
        QEventLoop loop;
        QVERIFY(wait(loop, 200ms) >= 190);
    }

    void waitCanBeCutShort()
    {
        QEventLoop loop;
        QTimer::singleShot(100, &loop, &QEventLoop::quit);
        QVERIFY(wait(loop, 3s) < 1500);
    }
};

QTEST_GUILESS_MAIN(TestSession)
#include "tst_session.moc"

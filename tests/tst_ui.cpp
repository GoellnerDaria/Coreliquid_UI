// Widget behaviour, run on Qt's offscreen platform. Set CORELIQUID_GRAB_DIR to
// also save screenshots of the window.

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/CurveChart.h"
#include "ui/ErrorBanner.h"
#include "ui/MainWindow.h"
#include "ui/TrayController.h"

#include <QAction>
#include <QLabel>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace coreliquid;

namespace {

class Daemon : public QObject {
public:
    Daemon(const QString &path, const QString &capsAnswer)
        : caps(capsAnswer)
    {
        QLocalServer::removeServer(path);
        m_server.listen(path);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            QLocalSocket *client = m_server.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, this, [this, client] {
                const QByteArray command = client->readAll().trimmed();
                client->write(command == "CAPS" ? caps.toLatin1()
                        : command == "STATUS"   ? "OK " + active + " temp=" + temperature
                            + " pump=1694 fan1=1000 fan2=1001 "
                              "fan3=1002 wbfan=589"
                        : command == "GETPROFILE" ? stored
                                                  : change);
                client->write("\n");
                client->flush();
                client->disconnectFromServer();
            });
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        });
    }

    QString caps;
    QByteArray active = "mode=5";
    QByteArray temperature = "48";
    QByteArray stored = "ERR no profile configured";
    QByteArray change = "OK"; ///< The answer to MODE and PROFILE

private:
    QLocalServer m_server;
};

void grab(QWidget &widget, const char *name)
{
    const QByteArray dir = qgetenv("CORELIQUID_GRAB_DIR");
    if (!dir.isEmpty())
        widget.grab().save(QString::fromLocal8Bit(dir) + QLatin1Char('/')
            + QString::fromLatin1(name) + QStringLiteral(".png"));
}

template<typename T> T *labelWith(QWidget &root, const QString &text)
{
    const QList<T *> widgets = root.findChildren<T *>();
    // "Apply" is also the start of "Apply saved version"
    for (T *widget : widgets) {
        if (widget->text() == text)
            return widget;
    }
    for (T *widget : widgets) {
        if (widget->text().contains(text))
            return widget;
    }
    return nullptr;
}

QByteArray storedProfile(const QByteArray &id, const FanCurves &curves)
{
    return "OK id=" + id + " radiator=" + serializeCurve(curves.radiator).toLatin1()
        + " waterblock=" + serializeCurve(curves.waterblock).toLatin1()
        + " pump=" + serializeCurve(curves.pump).toLatin1();
}

QAction *trayAction(const TrayController &tray, const QString &text)
{
    const QList<QAction *> actions = tray.menu()->actions();
    for (QAction *action : actions) {
        if (action->text() == text)
            return action;
    }
    return nullptr;
}

const auto kCapsCurves = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=1 rpm=1");
const auto kCapsPlain = QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=0");

} // namespace

class TestUi : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    QString sock() const { return m_dir.filePath(QStringLiteral("s.sock")); }

private slots:
    void initTestCase()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        QCoreApplication::setOrganizationName(QStringLiteral("coreliquid-test"));
        QStandardPaths::setTestModeEnabled(true);
    }

    void clampKeepsPointsBetweenNeighbours()
    {
        const Curve curve = defaultFanCurves().radiator;
        QCOMPARE(CurveChart::clampPoint(curve, 2, { 200, 50 }, FanGroup::Radiator).temperature,
            curve[3].temperature - 1);
        QCOMPARE(CurveChart::clampPoint(curve, 2, { -5, 50 }, FanGroup::Radiator).temperature,
            curve[1].temperature + 1);
    }

    void clampEnforcesFloorsAndFullSpeed()
    {
        const Curve curve = defaultFanCurves().pump;
        QCOMPARE(
            CurveChart::clampPoint(curve, 1, { 40, 0 }, FanGroup::Pump).duty, kMinimumPumpDuty);
        QCOMPARE(CurveChart::clampPoint(curve, 1, { 40, 150 }, FanGroup::Pump).duty, 100);
        const CurvePoint last = CurveChart::clampPoint(curve, 6, { 100, 40 }, FanGroup::Pump);
        QCOMPARE(last.duty, 100);
        QCOMPARE(last.temperature, kMaximumFullSpeedTemperature);
    }

    void draggingStaysValidAndReportsOnce()
    {
        CurveChart chart(FanGroup::Pump, QStringLiteral("Pump"));
        chart.resize(300, 240);
        chart.setCurve(defaultFanCurves().pump);
        chart.show();
        QSignalSpy edited(&chart, &CurveChart::curveEdited);

        const QPoint start = chart.pointPosition(1).toPoint();
        QTest::mousePress(&chart, Qt::LeftButton, { }, start);
        QMouseEvent move(QEvent::MouseMove, QPointF(start.x(), chart.height() - 1),
            chart.mapToGlobal(QPointF(start.x(), chart.height() - 1)), Qt::NoButton, Qt::LeftButton,
            Qt::NoModifier);
        QCoreApplication::sendEvent(&chart, &move);
        QTest::mouseRelease(&chart, Qt::LeftButton, { }, QPoint(start.x(), chart.height() - 1));

        QCOMPARE(edited.size(), 1);
        QCOMPARE(chart.curve()[1].duty, kMinimumPumpDuty);
        QVERIFY(validateCurve(chart.curve(), FanGroup::Pump).isEmpty());
    }

    void bannerShowsOnlyForProblems()
    {
        ErrorBanner banner;
        banner.showReport(describeHealth(Health::NotRunning));
        QVERIFY(!banner.isHidden());
        banner.showReport(describeHealth(Health::Healthy));
        QVERIFY(banner.isHidden());
    }

    void disconnectedWindowExplainsAndOffersStart()
    {
        DriverClient client(m_dir.filePath(QStringLiteral("absent.sock")));
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("a.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        QSignalSpy failed(&state, &DriverState::pollFailed);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCoreApplication::processEvents();

        QVERIFY(labelWith<QLabel>(window, QStringLiteral("not running")));
        QVERIFY(labelWith<QPushButton>(window, QStringLiteral("Start service"))->isVisible());
        QVERIFY(!labelWith<QPushButton>(window, QStringLiteral("Apply"))->isEnabled());
        grab(window, "disconnected");
    }

    void withoutCurveSupportCustomProfilesAreExplained()
    {
        Daemon daemon(sock(), kCapsPlain);
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("b.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        QCoreApplication::processEvents();

        QVERIFY(labelWith<QLabel>(window, QStringLiteral("does not support"))->isVisible());
        QVERIFY(!labelWith<QPushButton>(window, QStringLiteral("New"))->isEnabled());
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("48 °C")));
        QVERIFY(labelWith<QPushButton>(window, QStringLiteral("Apply"))->isEnabled());
        grab(window, "plain");
    }

    void changeTheDriverCouldNotSaveIsExplained()
    {
        Daemon daemon(sock(), kCapsPlain);
        daemon.change = "OK saved=0";
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("d.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        const QString notice = QStringLiteral("could not save it");
        controller.apply(builtinProfileId(Mode::Smart));
        QTRY_VERIFY_WITH_TIMEOUT(labelWith<QLabel>(window, notice), 3000);
        QVERIFY(labelWith<QLabel>(window, notice)->isVisible());
        grab(window, "unsaved");

        // Applying again, from the tray for instance, settles it
        daemon.change = "OK";
        controller.apply(builtinProfileId(Mode::Smart));
        QTRY_VERIFY_WITH_TIMEOUT(!controller.isApplying(), 3000);
        QVERIFY(!labelWith<QLabel>(window, notice));
    }

    void withCurveSupportEditorIsShown()
    {
        Daemon daemon(sock(), kCapsCurves);
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("c.ini")));
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        daemon.active = "mode=3 profile=" + id.toLatin1();
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        QCoreApplication::processEvents();

        QVERIFY(labelWith<QPushButton>(window, QStringLiteral("New"))->isEnabled());
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("1694 RPM")));
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("Active: Night")));
        // The active profile is what the window opens on
        QCOMPARE(window.findChild<QListWidget *>()->currentItem()->text(), QStringLiteral("Night"));
        grab(window, "curves");
    }

    void outdatedDriverDisablesSwitchingInWindowAndTray()
    {
        Daemon daemon(sock(), QStringLiteral("ERR unknown command"));
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("e.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        TrayController tray(&state, &store, &controller, &problems);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        QVERIFY(labelWith<QLabel>(window, QStringLiteral("Please update the driver"))->isVisible());
        QVERIFY(!labelWith<QPushButton>(window, QStringLiteral("Apply"))->isEnabled());
        QVERIFY(!trayAction(tray, QStringLiteral("Silent"))->isEnabled());
        QVERIFY(trayAction(tray, QStringLiteral("Smart"))->isChecked());
        grab(window, "outdated");

        daemon.caps = kCapsPlain;
        state.pollNow();
        QTRY_VERIFY_WITH_TIMEOUT(
            labelWith<QPushButton>(window, QStringLiteral("Apply"))->isEnabled(), 3000);
        QVERIFY(trayAction(tray, QStringLiteral("Silent"))->isEnabled());
    }

    void unknownProfileIsNamedAndCanBeAdded()
    {
        Daemon daemon(sock(), kCapsCurves);
        daemon.active = "mode=3 profile=from-ctl";
        daemon.stored = storedProfile("from-ctl", defaultFanCurves());
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("f.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);

        QVERIFY(labelWith<QLabel>(window, QStringLiteral("Unknown custom profile")));
        auto *add = labelWith<QPushButton>(window, QStringLiteral("Add to my profiles"));
        QVERIFY(add->isVisible());
        grab(window, "unknown");
        add->click();
        QTRY_VERIFY_WITH_TIMEOUT(store.profile(QStringLiteral("from-ctl")), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!add->isVisible(), 3000);
        QCOMPARE(window.findChild<QListWidget *>()->currentItem()->text(),
            store.profile(QStringLiteral("from-ctl"))->name);
    }

    void differingCurvesOfferTheSavedVersion()
    {
        Daemon daemon(sock(), kCapsCurves);
        FanCurves running = defaultFanCurves();
        running.pump[0].duty = 90;
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("g.ini")));
        const QByteArray id = store.create(QStringLiteral("Night"), defaultFanCurves()).toLatin1();
        daemon.active = "mode=3 profile=" + id;
        daemon.stored = storedProfile(id, running);
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        window.show();
        state.start();
        auto *apply = labelWith<QPushButton>(window, QStringLiteral("Apply saved version"));
        QTRY_VERIFY_WITH_TIMEOUT(apply->isVisible(), 3000);
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("differ"))->isVisible());
        grab(window, "differ");

        daemon.stored = storedProfile(id, defaultFanCurves());
        apply->click();
        QTRY_VERIFY_WITH_TIMEOUT(!apply->isVisible(), 3000);
    }

    void disconnectedCoolerIsShownWhileItLastsAndNotifiedOnce()
    {
        Daemon daemon(sock(), kCapsCurves);
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("h.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        TrayController tray(&state, &store, &controller, &problems);
        QSignalSpy notified(&tray, &TrayController::notified);
        QSignalSpy polled(&state, &DriverState::statusChanged);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        const auto poll = [&] {
            const qsizetype before = polled.size();
            state.pollNow();
            QTRY_VERIFY_WITH_TIMEOUT(polled.size() > before, 3000);
        };
        const auto banner
            = [&] { return labelWith<QLabel>(window, QStringLiteral("cooler is not connected")); };
        auto *apply = labelWith<QPushButton>(window, QStringLiteral("Apply"));
        QVERIFY(!banner());
        QVERIFY(apply->isEnabled());

        for (int occurrence = 1; occurrence <= 2; ++occurrence) {
            daemon.active = "mode=5 aio=0";
            poll();
            poll();
            QVERIFY(banner() && banner()->isVisible());
            QCOMPARE(notified.size(), occurrence);
            QVERIFY(!apply->isEnabled());
            QVERIFY(apply->toolTip().contains(QStringLiteral("not connected")));
            QVERIFY(!trayAction(tray, QStringLiteral("Silent"))->isEnabled());
            grab(window, "cooler");

            daemon.active = "mode=5 aio=1";
            poll();
            QVERIFY(!banner());
            QVERIFY(apply->isEnabled());
            QVERIFY(trayAction(tray, QStringLiteral("Silent"))->isEnabled());
        }
        QCOMPARE(notified.size(), 2);
    }

    void failedSensorIsExplainedBesideOtherProblems()
    {
        Daemon daemon(sock(), kCapsCurves);
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("i.ini")));
        ProfileController controller(&state, &store);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &controller, &problems);
        TrayController tray(&state, &store, &controller, &problems);
        QSignalSpy notified(&tray, &TrayController::notified);
        QSignalSpy polled(&state, &DriverState::statusChanged);
        window.show();
        state.start();
        QTRY_VERIFY_WITH_TIMEOUT(state.isConnected(), 3000);
        const auto poll = [&] {
            const qsizetype before = polled.size();
            state.pollNow();
            QTRY_VERIFY_WITH_TIMEOUT(polled.size() > before, 3000);
        };
        const auto shows = [&](const char *text) {
            const auto *label = labelWith<QLabel>(window, QString::fromUtf8(text));
            return label && label->isVisible();
        };
        QVERIFY(shows("48 °C"));

        daemon.active = "mode=5 aio=1 sensor=0";
        daemon.temperature = "0";
        poll();
        poll();
        QVERIFY(shows("CPU temperature cannot be read"));
        QVERIFY(shows("For safety"));
        QVERIFY(shows("—"));
        QVERIFY(!shows("0 °C"));
        QCOMPARE(notified.size(), 1);
        // Unlike without a cooler, switching works
        QVERIFY(labelWith<QPushButton>(window, QStringLiteral("Apply"))->isEnabled());
        grab(window, "sensor");

        daemon.active = "mode=5 aio=0 sensor=0";
        poll();
        QVERIFY(shows("CPU temperature cannot be read"));
        QVERIFY(shows("cooler is not connected"));
        QCOMPARE(notified.size(), 2);
        grab(window, "cooler-and-sensor");

        daemon.active = "mode=5 aio=1 sensor=1";
        daemon.temperature = "48";
        poll();
        QVERIFY(!shows("CPU temperature cannot be read"));
        QVERIFY(shows("48 °C"));
        QCOMPARE(notified.size(), 2);
    }
};

QTEST_MAIN(TestUi)
#include "tst_ui.moc"

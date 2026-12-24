// Widget behaviour, run on Qt's offscreen platform. Set CORELIQUID_GRAB_DIR to
// also save screenshots of the window.

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/CurveChart.h"
#include "ui/ErrorBanner.h"
#include "ui/MainWindow.h"

#include <QLabel>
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
                        : command == "STATUS"
                        ? QByteArray("OK mode=5 temp=48 pump=1694 fan1=1000 fan2=1001 "
                                     "fan3=1002 wbfan=589")
                        : change);
                client->write("\n");
                client->flush();
                client->disconnectFromServer();
            });
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        });
    }

    QString caps;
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
    for (T *widget : widgets) {
        if (widget->text().contains(text))
            return widget;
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
        MainWindow window(&state, &service, &store, &controller);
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
        MainWindow window(&state, &service, &store, &controller);
        window.show();
        QSignalSpy connected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(connected.size(), 1, 3000);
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
        MainWindow window(&state, &service, &store, &controller);
        window.show();
        QSignalSpy connected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(connected.size(), 1, 3000);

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
        store.setActiveId(id);
        ProfileController controller(&state, &store);
        MainWindow window(&state, &service, &store, &controller);
        window.show();
        QSignalSpy connected(&state, &DriverState::reconnected);
        state.start();
        QTRY_COMPARE_WITH_TIMEOUT(connected.size(), 1, 3000);
        QCoreApplication::processEvents();

        QVERIFY(labelWith<QPushButton>(window, QStringLiteral("New"))->isEnabled());
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("1694 RPM")));
        grab(window, "curves");
    }
};

QTEST_MAIN(TestUi)
#include "tst_ui.moc"

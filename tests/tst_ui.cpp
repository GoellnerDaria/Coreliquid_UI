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
#include "ui/Theme.h"
#include "ui/TrayController.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include <cmath>
#include <memory>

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
                client->write(command == "CAPS"   ? caps.toLatin1()
                        : command == "STATUS"     ? "OK " + active + " temp=" + temperature + speeds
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
    QByteArray speeds = " pump=1694 fan1=1000 fan2=1001 fan3=1002 wbfan=589";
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

/// The window with everything behind it, connected to a daemon.
struct App {
    App(const QTemporaryDir &dir, const char *settings, const QString &caps = kCapsCurves)
        : daemon(dir.filePath(QStringLiteral("s.sock")), caps)
        , client(dir.filePath(QStringLiteral("s.sock")))
        , store(dir.filePath(QString::fromLatin1(settings)))
    {
    }

    bool start()
    {
        window.show();
        window.activateWindow();
        state.start();
        return QTest::qWaitFor([this] { return state.isConnected(); }, 3000);
    }

    bool poll()
    {
        QSignalSpy polled(&state, &DriverState::statusChanged);
        state.pollNow();
        return polled.wait(3000);
    }

    Daemon daemon;
    DriverClient client;
    DriverState state { &client };
    ServiceControl service;
    ProfileStore store;
    ProfileController controller { &state, &store };
    ProblemMonitor problems { &state };
    MainWindow window { &state, &service, &store, &controller, &problems };
};

double contrast(const QColor &a, const QColor &b)
{
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
            + 0.0722 * linear(color.blueF());
    };
    const double x = luminance(a);
    const double y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

/// The contrast of whatever stands out most from the background, as really painted.
double contrastIn(const QImage &image, const QRect &area)
{
    QHash<QRgb, int> pixels;
    const QRect visible = area.intersected(image.rect());
    for (int y = visible.top(); y <= visible.bottom(); ++y) {
        for (int x = visible.left(); x <= visible.right(); ++x)
            ++pixels[image.pixel(x, y)];
    }
    QRgb background = 0;
    int most = 0;
    for (auto it = pixels.cbegin(); it != pixels.cend(); ++it) {
        if (it.value() > most) {
            most = it.value();
            background = it.key();
        }
    }
    double best = 1;
    for (auto it = pixels.cbegin(); it != pixels.cend(); ++it)
        best = std::max(best, contrast(QColor(it.key()), QColor(background)));
    return best;
}

/// Everything in the widget with text that is too hard to read.
QStringList unreadableIn(QWidget &root)
{
    if (QWidget *focus = root.focusWidget())
        focus->clearFocus(); // The ring would pass for text
    const QImage image = root.grab().toImage();
    QStringList found;
    const auto check = [&](const QString &text, const QRect &area) {
        const double actual = contrastIn(image, area);
        if (actual < 4.5)
            found << QStringLiteral("%1 (%2:1)").arg(text).arg(actual, 0, 'f', 2);
    };
    const auto areaOf = [&root](const QWidget *widget) {
        return QRect(widget->mapTo(&root, QPoint()), widget->size()).adjusted(3, 3, -3, -3);
    };
    for (const auto *label : root.findChildren<QLabel *>()) {
        if (label->isVisible() && !label->text().isEmpty())
            check(label->text(), areaOf(label));
    }
    for (const auto *button : root.findChildren<QAbstractButton *>()) {
        if (button->isVisible())
            check(button->text() + button->accessibleName(), areaOf(button));
    }
    for (const auto *list : root.findChildren<QListWidget *>()) {
        for (int row = 0; row < list->count(); ++row) {
            const QRect rect = list->visualItemRect(list->item(row)).adjusted(12, 3, -3, -3);
            check(
                list->item(row)->text(), rect.translated(list->viewport()->mapTo(&root, QPoint())));
        }
    }
    if (const auto *menu = qobject_cast<QMenu *>(&root)) {
        for (QAction *action : menu->actions()) {
            if (!action->isSeparator())
                check(action->text(), menu->actionGeometry(action));
        }
    }
    return found;
}

/// What Tab goes through, starting at the given widget, until it comes back to it.
QStringList tabStops(QWidget &window, QWidget *start)
{
    QStringList stops;
    start->setFocus();
    do {
        const QWidget *focus = window.focusWidget();
        const auto *button = qobject_cast<const QAbstractButton *>(focus);
        stops << (button && !button->text().isEmpty() ? button->text() : focus->accessibleName());
        QTest::keyClick(window.focusWidget(), Qt::Key_Tab);
    } while (window.focusWidget() != start && stops.size() < 30);
    return stops;
}

void useScheme(bool dark)
{
    emit QGuiApplication::styleHints()
        -> colorSchemeChanged(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
}

} // namespace

class TestUi : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<Theme> m_theme;

    QString sock() const { return m_dir.filePath(QStringLiteral("s.sock")); }

private slots:
    void initTestCase()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        QCoreApplication::setOrganizationName(QStringLiteral("coreliquid-test"));
        QCoreApplication::setApplicationVersion(QStringLiteral("1.2.3"));
        QStandardPaths::setTestModeEnabled(true);
        m_theme = std::make_unique<Theme>();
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

    void withoutCurveSupportCustomProfilesCanBeLookedAt()
    {
        App app(m_dir, "s.ini", kCapsPlain);
        app.store.create(QStringLiteral("Night"), defaultFanCurves());
        QVERIFY(app.start());
        auto *chart = app.window.findChild<CurveChart *>();
        QVERIFY(!chart->isVisible());

        QTest::keyClick(app.window.findChild<QListWidget *>(), Qt::Key_End);
        QVERIFY(chart->isVisible());
        auto *reason = labelWith<QLabel>(app.window, QStringLiteral("does not support"));
        QVERIFY(reason->isVisible());
        QVERIFY(reason->text().startsWith(QStringLiteral("Read-only")));
        QCOMPARE(chart->focusPolicy(), Qt::NoFocus);
        QVERIFY(!app.window.findChild<QSpinBox *>()->isVisible());

        // An update of the driver is noticed while the window is open
        app.daemon.caps = kCapsCurves;
        QVERIFY(app.poll());
        QVERIFY(app.window.findChild<QSpinBox *>()->isVisible());
        QVERIFY(!labelWith<QLabel>(app.window, QStringLiteral("Read-only")));
    }

    void finishedEditIsSavedAndNothingElse()
    {
        App app(m_dir, "t.ini");
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString other = app.store.create(QStringLiteral("Other"), defaultFanCurves());
        app.daemon.active = "mode=3 profile=" + id.toLatin1();
        QVERIFY(app.start());
        const auto saved = [&app](const QString &of) { return app.store.profile(of)->curves; };

        auto *chart = app.window.findChild<CurveChart *>();
        const QPoint start = chart->pointPosition(1).toPoint();
        QTest::mousePress(chart, Qt::LeftButton, { }, start);
        const QPointF to = QPointF(start) - QPointF(0, 40);
        QMouseEvent move(QEvent::MouseMove, to, chart->mapToGlobal(to), Qt::NoButton,
            Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(chart, &move);
        const FanCurves dragged = chart->curves();
        QVERIFY(dragged != defaultFanCurves());
        app.daemon.temperature = "61";
        QVERIFY(app.poll());
        QCOMPARE(chart->curves(), dragged);
        QCOMPARE(saved(id), defaultFanCurves());
        QTest::mouseRelease(chart, Qt::LeftButton, { }, to.toPoint());
        QCOMPARE(saved(id), dragged);

        auto *temperature = app.window.findChild<QSpinBox *>();
        temperature->setFocus();
        temperature->selectAll();
        QTest::keyClicks(temperature, QStringLiteral("3"));
        QVERIFY(app.poll());
        QTest::keyClicks(temperature, QStringLiteral("7"));
        QCOMPARE(saved(id), dragged);

        // Leaving for another profile finishes the entry, in the profile it was made in
        auto *list = app.window.findChild<QListWidget *>();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, { },
            list->visualItemRect(list->item(list->count() - 1)).center());
        QCOMPARE(saved(id)->radiator[1].temperature, 37);
        QCOMPARE(saved(other), defaultFanCurves());
        QCOMPARE(chart->curves(), defaultFanCurves());
        QCOMPARE(chart->selectedPoint(), 1);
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
        QVERIFY(labelWith<QLabel>(window, QStringLiteral("1694 rpm")));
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

    void missingReadingsShowAsDashes()
    {
        App app(m_dir, "j.ini");
        QVERIFY(app.start());
        QVERIFY(labelWith<QLabel>(app.window, QStringLiteral("1000 / 1001 / 1002 rpm")));

        app.daemon.temperature = "0";
        app.daemon.speeds.clear();
        QVERIFY(app.poll());
        QStringList spoken;
        for (const auto *label : app.window.findChildren<QLabel *>()) {
            if (label->isVisible() && label->text() == QStringLiteral("—"))
                spoken << label->accessibleName();
        }
        QCOMPARE(spoken,
            QStringList({ QStringLiteral("CPU temperature: —"), QStringLiteral("Pump: —"),
                QStringLiteral("Radiator fans: —"), QStringLiteral("Waterblock: —") }));
    }

    void profilesAreGroupedAndKeysSkipTheHeadings()
    {
        App app(m_dir, "k.ini");
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.daemon.active = "mode=3 profile=" + id.toLatin1();
        QVERIFY(app.start());

        auto *list = app.window.findChild<QListWidget *>();
        QStringList rows;
        for (int row = 0; row < list->count(); ++row)
            rows << list->item(row)->text();
        QCOMPARE(rows,
            QStringList({ QStringLiteral("Built-in"), QStringLiteral("Silent"),
                QStringLiteral("Balance"), QStringLiteral("Game"), QStringLiteral("Default"),
                QStringLiteral("Smart"), QStringLiteral("My profiles"), QStringLiteral("Night") }));

        const auto after = [list](Qt::Key key) {
            QTest::keyClick(list, key);
            return list->currentItem()->text();
        };
        QCOMPARE(list->currentItem()->text(), QStringLiteral("Night"));
        QCOMPARE(after(Qt::Key_Up), QStringLiteral("Smart"));
        QCOMPARE(after(Qt::Key_Down), QStringLiteral("Night"));
        QCOMPARE(after(Qt::Key_Home), QStringLiteral("Silent"));
        QCOMPARE(after(Qt::Key_Up), QStringLiteral("Silent"));
        QCOMPARE(after(Qt::Key_End), QStringLiteral("Night"));
        QCOMPARE(after(Qt::Key_PageUp), QStringLiteral("Silent"));
        QTest::mouseClick(
            list->viewport(), Qt::LeftButton, { }, list->visualItemRect(list->item(6)).center());
        QCOMPARE(list->currentItem()->text(), QStringLiteral("Silent"));

        QAccessibleInterface *spoken = QAccessible::queryAccessibleInterface(list);
        QCOMPARE(spoken->text(QAccessible::Name), QStringLiteral("Profiles"));
        QCOMPARE(spoken->child(7)->text(QAccessible::Name), QStringLiteral("Night, active"));
        QCOMPARE(spoken->child(5)->text(QAccessible::Name), QStringLiteral("Smart"));
    }

    void tabGoesThroughTheWindowFromTopToBottom()
    {
        App app(m_dir, "l.ini");
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.daemon.active = "mode=3 profile=" + id.toLatin1();
        QVERIFY(app.start());
        auto *list = app.window.findChild<QListWidget *>();
        QCOMPARE(app.window.focusWidget(), list);
        QCOMPARE(tabStops(app.window, list),
            QStringList({ QStringLiteral("Profiles"), QStringLiteral("New profile"),
                QStringLiteral("Duplicate"), QStringLiteral("More actions"),
                QStringLiteral("Radiator"),
                QStringLiteral("Radiator fans curve, point 1 of 7: 25 % at 30 °C"),
                QStringLiteral("Temperature of point 1 in °C"),
                QStringLiteral("Speed of point 1 in percent"), QStringLiteral("Apply"),
                QStringLiteral("Settings") }));

        app.daemon.active = "mode=3 profile=other";
        QVERIFY(app.poll());
        QCOMPARE(tabStops(app.window, list).last(), QStringLiteral("Add to my profiles"));
    }

    void tabReachesTheFixesForAMissingDriver()
    {
        ErrorBanner banner;
        banner.showReport(describeHealth(Health::NotRunning));
        banner.activateWindow();
        QCOMPARE(tabStops(banner, banner.findChild<QLineEdit *>()),
            QStringList({ QStringLiteral("Command that fixes this"), QStringLiteral("Copy"),
                QStringLiteral("Start service") }));
    }

    void applyKeepsTheFocus()
    {
        App app(m_dir, "m.ini");
        QVERIFY(app.start());
        auto *apply = labelWith<QPushButton>(app.window, QStringLiteral("Apply"));
        apply->setFocus();
        QTest::keyClick(apply, Qt::Key_Space);
        QVERIFY(!apply->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 3000);
        QCOMPARE(app.window.focusWidget(), apply);
    }

    void menusOpenByKeyboardAndHoldTheSettings()
    {
        App app(m_dir, "n.ini");
        QVERIFY(app.start());
        QToolButton *settings = nullptr;
        for (auto *button : app.window.findChildren<QToolButton *>()) {
            QVERIFY(!button->accessibleName().isEmpty());
            if (button->accessibleName() == QStringLiteral("Settings"))
                settings = button;
        }
        QVERIFY(settings);
        QStringList entries;
        for (const QAction *action : settings->menu()->actions())
            entries << action->text();
        QCOMPARE(entries,
            QStringList({ QStringLiteral("Keep running in the tray"),
                QStringLiteral("Start at login"), QString(), QStringLiteral("CoreLiquid 1.2.3"),
                QStringLiteral("Driver protocol 4") }));

        // Opening a menu waits for its end
        bool opened = false;
        QTimer::singleShot(0, settings, [&] {
            opened = settings->menu()->isVisible();
            QTest::keyClick(settings->menu(), Qt::Key_Down);
            QTest::keyClick(settings->menu(), Qt::Key_Return);
        });
        settings->setFocus();
        QTest::keyClick(settings, Qt::Key_Space);
        QTRY_VERIFY(opened);
        QCOMPARE(QSettings().value(QStringLiteral("window/closeToTray")).toBool(), false);
        settings->menu()->actions().first()->setChecked(true);
    }

    void textIsReadableAsPainted_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("light") << false;
        QTest::newRow("dark") << true;
    }

    void textIsReadableAsPainted()
    {
        QFETCH(bool, dark);
        const QFont before = QApplication::font();
        const auto restore = qScopeGuard([&] {
            QApplication::setFont(before);
            useScheme(false);
        });
        // Smooth edges would blend the text with its background
        QFont font = before;
        font.setStyleStrategy(QFont::NoAntialias);
        QApplication::setFont(font);

        App app(m_dir, dark ? "o.ini" : "p.ini");
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        app.daemon.active = "mode=3 profile=" + id.toLatin1();
        QVERIFY(app.start());
        // Switched while the window is open, so nothing may keep its old colours
        useScheme(!dark);
        app.window.grab();
        useScheme(dark);
        QCOMPARE(unreadableIn(app.window), QStringList());

        app.daemon.active = "mode=3 aio=0 sensor=0 profile=other";
        QVERIFY(app.poll());
        app.window.resize(app.window.width(), 1000);
        QCoreApplication::processEvents();
        QCOMPARE(unreadableIn(app.window), QStringList());

        for (auto *button : app.window.findChildren<QToolButton *>()) {
            button->menu()->ensurePolished();
            button->menu()->resize(button->menu()->sizeHint());
            QCOMPARE(unreadableIn(*button->menu()), QStringList());
        }

        ErrorBanner banner;
        banner.showReport(describeHealth(Health::NotRunning));
        QCOMPARE(unreadableIn(banner), QStringList());

        QStringList inDialog { QStringLiteral("not opened") };
        QTimer::singleShot(0, &app.window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            inDialog = unreadableIn(*dialog);
            grab(*dialog, dark ? "delete-dark" : "delete-light");
            dialog->reject();
        });
        for (QAction *action : app.window.findChildren<QAction *>()) {
            if (action->text().startsWith(QStringLiteral("Delete")))
                action->trigger();
        }
        QCOMPARE(inDialog, QStringList());
        QVERIFY(app.store.profile(id));
    }

    void nothingIsCutOffAtTheMinimumSize_data()
    {
        QTest::addColumn<double>("fontScale");
        QTest::newRow("usual font") << 1.0;
        QTest::newRow("large font") << 1.8;
    }

    void nothingIsCutOffAtTheMinimumSize()
    {
        QFETCH(double, fontScale);
        const QFont before = QApplication::font();
        const auto restore = qScopeGuard([&] { QApplication::setFont(before); });
        QApplication::setFont(scaledFont(before, fontScale));

        App app(m_dir, fontScale > 1 ? "q.ini" : "r.ini");
        const QString name(200, QLatin1Char('W'));
        const QString id = app.store.create(name, defaultFanCurves());
        app.daemon.active = "mode=3 aio=1 sensor=0 profile=" + id.toLatin1();
        app.daemon.change = "ERR " + QByteArray("something quite long went wrong ").repeated(8);
        QVERIFY(app.start());
        app.controller.apply(id);
        QTRY_VERIFY_WITH_TIMEOUT(
            labelWith<QLabel>(app.window, QStringLiteral("Could not apply")), 3000);
        app.window.resize(1, 1);
        QTest::qWait(50);
        grab(app.window, fontScale > 1 ? "minimum-large" : "minimum");

        const auto *area = app.window.findChild<QScrollArea *>();
        QCOMPARE(area->horizontalScrollBar()->maximum(), 0);
        for (const auto *label : app.window.findChildren<QLabel *>()) {
            if (!label->isVisible())
                continue;
            const QString text = label->text().left(40);
            // Names end in "…", and nothing else may
            if (text.contains(QStringLiteral("WWW")) && !label->wordWrap())
                continue;
            if (label->wordWrap())
                QVERIFY2(
                    label->height() >= label->heightForWidth(label->width()), qPrintable(text));
            else
                QVERIFY2(label->width() >= label->sizeHint().width(), qPrintable(text));
        }
        for (const auto *button : app.window.findChildren<QAbstractButton *>()) {
            if (button->isVisible())
                QVERIFY2(button->width() >= button->sizeHint().width()
                        && button->height() >= button->sizeHint().height(),
                    qPrintable(button->text()));
        }
    }
};

QTEST_MAIN(TestUi)
#include "tst_ui.moc"

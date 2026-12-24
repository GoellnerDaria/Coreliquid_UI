// Widget behaviour, run on Qt's offscreen platform. Set CORELIQUID_GRAB_DIR to
// also save screenshots of the window.

#include "core/BuiltinCurves.h"
#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/CurveChart.h"
#include "ui/ErrorBanner.h"
#include "ui/MainWindow.h"
#include "ui/QuitController.h"
#include "ui/Theme.h"
#include "ui/TrayController.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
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

#include <unistd.h>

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
                if (command.startsWith("PROFILE ") || command.startsWith("MODE "))
                    changes << command;
                if (command.startsWith("PROFILE ") && change.startsWith("OK"))
                    active = "mode=3 profile=" + command.split(' ').at(1);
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
    QByteArrayList changes; ///< Every MODE and PROFILE so far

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
    ProfileDrafts drafts { &store };
    ProfileController controller { &state, &store, &drafts };
    ProblemMonitor problems { &state };
    MainWindow window { &state, &service, &store, &drafts, &controller, &problems };
    TrayController tray { &state, &store, &drafts, &controller, &problems };
    bool sessionEnds = false;
    QuitController quit { &drafts, &controller, &window, [this] { return sessionEnds; } };
    QMetaObject::Connection trayQuit
        = QObject::connect(&tray, &TrayController::quitRequested, &quit, &QuitController::request);
};

FanCurves louderCurves()
{
    FanCurves curves = defaultFanCurves();
    curves.radiator[0].duty = 44;
    return curves;
}

/// An App whose saved profile "Night" is active and selected, and one more, "Day".
struct NightApp : App {
    NightApp(const QTemporaryDir &dir, const char *settings)
        : App(dir, settings)
        , file(dir.filePath(QString::fromLatin1(settings)))
    {
        night = store.create(QStringLiteral("Night"), defaultFanCurves());
        day = store.create(QStringLiteral("Day"), defaultFanCurves());
        daemon.active = "mode=3 profile=" + night.toLatin1();
        daemon.stored = storedProfile(night.toLatin1(), defaultFanCurves());
    }

    bool start()
    {
        return App::start() && QTest::qWaitForWindowActive(&window)
            && QTest::qWaitFor([this] { return list()->currentItem()->text() == "Night"; });
    }

    QListWidget *list() const { return window.findChild<QListWidget *>(); }
    CurveChart *chart() const { return window.findChild<CurveChart *>(); }
    QSpinBox *temperature() const { return window.findChild<QSpinBox *>(); }
    QPushButton *button(const char *text)
    {
        return labelWith<QPushButton>(window, QString::fromLatin1(text));
    }
    bool shows(const char *text)
    {
        const auto *label = labelWith<QLabel>(window, QString::fromUtf8(text));
        return label && label->isVisible();
    }
    QPoint rowOf(const char *name) const
    {
        const auto *item = list()->findItems(QString::fromLatin1(name), Qt::MatchExactly).first();
        return list()->visualItemRect(item).center();
    }
    void click(QWidget *widget) { QTest::mouseClick(widget, Qt::LeftButton); }
    /// Leaves the value unfinished: no Enter, and the focus stays.
    void type(const char *value)
    {
        temperature()->setFocus();
        temperature()->selectAll();
        QTest::keyClicks(temperature(), QString::fromLatin1(value));
    }
    QMessageBox *question() const
    {
        return qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    }
    void answer(const char *text)
    {
        click(labelWith<QPushButton>(*question(), QLatin1String(text)));
    }
    bool settle()
    {
        return QTest::qWaitFor([this] { return !controller.isApplying(); }, 3000);
    }
    void setWritable(bool writable) const
    {
        QFile::setPermissions(
            file, writable ? QFile::ReadOwner | QFile::WriteOwner : QFile::ReadOwner);
    }

    QString file;
    QString night;
    QString day;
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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

    void builtinModesShowTheirCurvesWhereTheyAreKnown()
    {
        NightApp app(m_dir, "s1.ini");
        QVERIFY(app.start());
        const auto select = [&app](const char *name) {
            QTest::mouseClick(app.list()->viewport(), Qt::LeftButton, { }, app.rowOf(name));
        };
        for (const auto &[name, mode] : { std::pair { "Silent", Mode::Silent },
                 { "Balance", Mode::Balance }, { "Game", Mode::Game } }) {
            select(name);
            QVERIFY(app.chart()->isVisible());
            QCOMPARE(app.chart()->curves(), *builtinCurves(mode));
            QVERIFY(app.chart()->accessibleName().contains(QStringLiteral("approximate")));
            QVERIFY(app.shows("approximate"));
            QCOMPARE(app.chart()->focusPolicy(), Qt::NoFocus);
            QVERIFY(!app.temperature()->isVisible());
            QVERIFY(!app.button("Save")->isVisible());
            QVERIFY(app.button("Duplicate")->isVisible());
            QVERIFY(app.button("Duplicate")->isEnabled());
        }
        for (const char *name : { "Default", "Smart" }) {
            select(name);
            QVERIFY(!app.chart()->isVisible());
            QVERIFY(!app.shows("approximate"));
            QVERIFY(!app.button("Duplicate")->isVisible());
        }

        select("Night");
        QCOMPARE(app.chart()->curves(), defaultFanCurves());
        QVERIFY(app.temperature()->isVisible());
        QVERIFY(!app.shows("approximate"));
        QVERIFY(!app.chart()->accessibleName().contains(QStringLiteral("approximate")));
        QCOMPARE(app.drafts.ids(), QStringList());
    }

    void copyOfABuiltinModeIsAnEditableProfile()
    {
        NightApp app(m_dir, "s2.ini");
        QVERIFY(app.start());
        QTest::mouseClick(app.list()->viewport(), Qt::LeftButton, { }, app.rowOf("Silent"));
        QString told;
        QTimer::singleShot(0, &app.window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            told = dialog->findChild<QLabel *>()->text();
            grab(*dialog, "duplicate-builtin");
            QTest::keyClick(dialog->findChild<QLineEdit *>(), Qt::Key_Return);
        });
        app.click(app.button("Duplicate"));
        QVERIFY(told.contains(QStringLiteral("approximate")));
        QVERIFY(told.contains(QStringLiteral("raised")));

        QCOMPARE(app.list()->currentItem()->text(), QStringLiteral("Silent copy"));
        QCOMPARE(app.chart()->curves(), *customCurvesLike(Mode::Silent));
        QVERIFY(app.temperature()->isVisible());
        QVERIFY(!app.shows("approximate"));
        app.chart()->setFocus();
        QTest::keyClick(app.chart(), Qt::Key_Up);
        QVERIFY(app.button("Save")->isEnabled());
        QCOMPARE(app.daemon.changes, QByteArrayList());
    }

    void builtinModeSaysWhyItCannotBeCopied()
    {
        App app(m_dir, "s3.ini", kCapsPlain);
        app.daemon.active = "mode=0";
        const auto *duplicate = labelWith<QPushButton>(app.window, QStringLiteral("Duplicate"));
        const auto shows = [&app](const char *text) {
            const auto *label = labelWith<QLabel>(app.window, QString::fromLatin1(text));
            return label && label->isVisible();
        };
        app.window.show();
        QVERIFY(duplicate->isVisible() && !duplicate->isEnabled());
        QVERIFY(shows("until the driver is connected"));

        QVERIFY(app.start());
        QVERIFY(app.window.findChild<CurveChart *>()->isVisible());
        QVERIFY(duplicate->isVisible() && !duplicate->isEnabled());
        QVERIFY(shows("does not support"));

        app.daemon.caps = QStringLiteral("OK version=3 curves=0");
        QVERIFY(app.poll());
        QTRY_VERIFY(app.state.isOutdated());
        QVERIFY(!duplicate->isEnabled());
        QVERIFY(shows("update the driver to use custom"));

        app.daemon.caps = kCapsCurves;
        QVERIFY(app.poll());
        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(!shows("does not support"));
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

    void finishedEditBecomesADraftAndNothingElse()
    {
        App app(m_dir, "t.ini");
        const QString id = app.store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString other = app.store.create(QStringLiteral("Other"), defaultFanCurves());
        app.daemon.active = "mode=3 profile=" + id.toLatin1();
        QVERIFY(app.start());
        const auto draft = [&app](const QString &of) { return app.drafts.curves(of); };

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
        QCOMPARE(draft(id), defaultFanCurves());
        QTest::mouseRelease(chart, Qt::LeftButton, { }, to.toPoint());
        QCOMPARE(draft(id), dragged);

        auto *temperature = app.window.findChild<QSpinBox *>();
        temperature->setFocus();
        temperature->selectAll();
        QTest::keyClicks(temperature, QStringLiteral("3"));
        QVERIFY(app.poll());
        QTest::keyClicks(temperature, QStringLiteral("7"));
        QCOMPARE(draft(id), dragged);

        // Leaving for another profile finishes the entry, in the profile it was made in
        auto *list = app.window.findChild<QListWidget *>();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, { },
            list->visualItemRect(list->item(list->count() - 1)).center());
        QCOMPARE(draft(id)->radiator[1].temperature, 37);
        QCOMPARE(draft(other), defaultFanCurves());
        QCOMPARE(chart->curves(), defaultFanCurves());
        QCOMPARE(chart->selectedPoint(), 1);

        // It is still there on the way back, and nothing was stored or sent
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(chart->curves(), *draft(id));
        QCOMPARE(app.store.profile(id)->curves, defaultFanCurves());
        QCOMPARE(app.daemon.changes, QByteArrayList());
    }

    void changeTheDriverCouldNotSaveIsExplained()
    {
        Daemon daemon(sock(), kCapsPlain);
        daemon.change = "OK saved=0";
        DriverClient client(sock());
        DriverState state(&client);
        ServiceControl service;
        ProfileStore store(m_dir.filePath(QStringLiteral("d.ini")));
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
        TrayController tray(&state, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
        TrayController tray(&state, &store, &drafts, &controller, &problems);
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
        ProfileDrafts drafts(&store);
        ProfileController controller(&state, &store, &drafts);
        ProblemMonitor problems(&state);
        MainWindow window(&state, &service, &store, &drafts, &controller, &problems);
        TrayController tray(&state, &store, &drafts, &controller, &problems);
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

    void buttonsFollowTheDraft()
    {
        NightApp app(m_dir, "d1.ini");
        QVERIFY(app.start());
        auto *save = app.button("Save");
        auto *discard = app.button("Discard");
        auto *apply = app.button("Apply");
        QVERIFY(save->isVisible() && !save->isEnabled());
        QVERIFY(discard->isVisible() && !discard->isEnabled());

        app.chart()->setFocus();
        QTest::keyClick(app.chart(), Qt::Key_Up);
        QVERIFY(save->isEnabled() && discard->isEnabled());
        QCOMPARE(apply->text(), QStringLiteral("Save and apply"));

        discard->setFocus();
        QTest::keyClick(discard, Qt::Key_Space);
        QCOMPARE(app.chart()->curves(), defaultFanCurves());
        QVERIFY(!save->isEnabled() && !discard->isEnabled());
        QCOMPARE(apply->text(), QStringLiteral("Apply"));
        // Not on Apply, which a second press of Space would then trigger
        QCOMPARE(app.window.focusWidget(), app.chart());
        QCOMPARE(app.daemon.changes, QByteArrayList());

        QTest::keyClick(app.chart(), Qt::Key_Up);
        const FanCurves louder = app.chart()->curves();
        app.click(save);
        QVERIFY(!save->isEnabled());
        QCOMPARE(app.store.profile(app.night)->curves, louder);
        QVERIFY(app.settle());
        QCOMPARE(
            app.daemon.changes, QByteArrayList { profileCommand(app.night, louder).toLatin1() });

        // Elsewhere, Save only saves, and Apply does both
        app.list()->setFocus();
        QTest::keyClick(app.list(), Qt::Key_Down);
        app.drafts.edit(app.day, louderCurves());
        app.click(save);
        QCOMPARE(app.store.profile(app.day)->curves, louderCurves());
        app.drafts.edit(app.day, defaultFanCurves());
        app.click(apply);
        QVERIFY(app.settle());
        QCOMPARE(app.store.profile(app.day)->curves, defaultFanCurves());
        QCOMPARE(app.daemon.changes.size(), 2);
        QCOMPARE(app.daemon.changes.last(), profileCommand(app.day, defaultFanCurves()).toLatin1());

        QTest::keyClick(app.list(), Qt::Key_Home);
        QVERIFY(!save->isVisible() && !discard->isVisible());
    }

    void typedValueCountsForEveryAction_data()
    {
        QTest::addColumn<QByteArray>("action");
        for (const char *action : { "Save", "Save by click()", "Save and apply", "select", "quit" })
            QTest::newRow(action) << QByteArray(action);
    }

    void typedValueCountsForEveryAction()
    {
        QFETCH(QByteArray, action);
        NightApp app(m_dir, "d2.ini");
        QVERIFY(app.start());
        app.type("33");
        // The buttons offer it before it is finished
        QVERIFY(app.button("Save")->isEnabled());
        QVERIFY(app.button("Save and apply"));

        if (action == "Save")
            app.click(app.button("Save"));
        else if (action == "Save by click()")
            app.button("Save")->click();
        else if (action == "Save and apply")
            app.click(app.button("Save and apply"));
        else if (action == "select")
            app.list()->setCurrentRow(1);
        else
            app.quit.request();

        QCOMPARE(app.drafts.curves(app.night)->radiator[0].temperature, 33);
        QCOMPARE(app.drafts.has(app.night), action == "select" || action == "quit");
        QCOMPARE(app.question() != nullptr, action == "quit");
        app.settle();
    }

    void typedValueCanBeDiscardedAndAppliesNoChangeWithoutOne()
    {
        NightApp app(m_dir, "d3.ini");
        QVERIFY(app.start());
        app.type("33");
        app.click(app.button("Discard"));
        QVERIFY(!app.drafts.has(app.night));
        QCOMPARE(app.temperature()->value(), 30);

        // Neither an empty field nor the value it had is a change
        app.type("33");
        app.temperature()->selectAll();
        QTest::keyClick(app.temperature(), Qt::Key_Backspace);
        QVERIFY(!app.button("Save")->isEnabled());
        QTest::keyClicks(app.temperature(), QStringLiteral("30"));
        QVERIFY(!app.button("Save")->isEnabled());
    }

    void unsavedChangesAreMarkedInTheList_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("light") << false;
        QTest::newRow("dark") << true;
    }

    void unsavedChangesAreMarkedInTheList()
    {
        QFETCH(bool, dark);
        const auto restore = qScopeGuard([] { useScheme(false); });
        useScheme(dark);
        NightApp app(m_dir, dark ? "d4.ini" : "d5.ini");
        QVERIFY(app.start());
        QTest::qWait(50); // Until the rows have their final place
        // Where the dot belongs, right of the name
        const auto contrastRightOf = [&app](const char *name) {
            QRect row = app.list()->visualItemRect(
                app.list()->findItems(QString::fromLatin1(name), Qt::MatchExactly).first());
            row.setLeft(row.right() - app.list()->fontMetrics().height() - 4);
            // The list has no background of its own
            row.translate(app.list()->viewport()->mapTo(&app.window, QPoint()));
            return contrastIn(app.window.grab().toImage(), row.adjusted(0, 6, -6, -6));
        };
        QVERIFY(contrastRightOf("Night") < 1.2);
        QVERIFY(contrastRightOf("Day") < 1.2);
        app.drafts.edit(app.night, louderCurves());
        app.drafts.edit(app.day, louderCurves());
        QCOMPARE_GE(contrastRightOf("Night"), 4.5);
        QCOMPARE_GE(contrastRightOf("Day"), 4.5);

        QAccessibleInterface *spoken = QAccessible::queryAccessibleInterface(app.list());
        QCOMPARE(spoken->child(7)->text(QAccessible::Name),
            QStringLiteral("Night, active, unsaved changes"));
        QCOMPARE(spoken->child(8)->text(QAccessible::Name), QStringLiteral("Day, unsaved changes"));
        app.drafts.discard(app.day);
        QCOMPARE(spoken->child(8)->text(QAccessible::Name), QStringLiteral("Day"));
        QVERIFY(contrastRightOf("Day") < 1.2);
    }

    void doubleClickAppliesWhatIsShownAndTheTrayWhatIsSaved()
    {
        NightApp app(m_dir, "d6.ini");
        QVERIFY(app.start());
        app.drafts.edit(app.day, louderCurves());
        QVERIFY(!trayAction(app.tray, QStringLiteral("Day")));
        trayAction(app.tray, QStringLiteral("Day (saved version)"))->trigger();
        QVERIFY(app.settle());
        QCOMPARE(app.daemon.changes,
            QByteArrayList { profileCommand(app.day, defaultFanCurves()).toLatin1() });
        QVERIFY(app.drafts.has(app.day));

        QTest::mouseClick(app.list()->viewport(), Qt::LeftButton, { }, app.rowOf("Day"));
        QTest::mouseDClick(app.list()->viewport(), Qt::LeftButton, { }, app.rowOf("Day"));
        QVERIFY(app.settle());
        QCOMPARE(app.daemon.changes.size(), 2);
        QCOMPARE(app.daemon.changes.last(), profileCommand(app.day, louderCurves()).toLatin1());
        QVERIFY(!app.drafts.has(app.day));
        QVERIFY(trayAction(app.tray, QStringLiteral("Day")));
    }

    void savedVersionFromTheNoteKeepsTheDraft()
    {
        NightApp app(m_dir, "d7.ini");
        FanCurves running = defaultFanCurves();
        running.pump[0].duty = 90;
        app.daemon.stored = storedProfile(app.night.toLatin1(), running);
        QVERIFY(app.start());
        QTRY_VERIFY(app.button("Apply saved version")->isVisible());
        app.drafts.edit(app.night, louderCurves());
        app.click(app.button("Apply saved version"));
        QVERIFY(app.settle());
        QCOMPARE(app.daemon.changes,
            QByteArrayList { profileCommand(app.night, defaultFanCurves()).toLatin1() });
        QCOMPARE(app.chart()->curves(), louderCurves());
        QVERIFY(app.drafts.has(app.night));
    }

    void savedButNotRunningIsExplained()
    {
        NightApp app(m_dir, "d8.ini");
        QVERIFY(app.start());
        QSignalSpy notified(&app.tray, &TrayController::notified);
        app.daemon.change = "ERR cooler not connected";
        app.drafts.edit(app.night, louderCurves());
        app.click(app.button("Save"));
        QTRY_VERIFY(app.shows("“Night” is saved but not running yet: cooler not connected"));
        QCOMPARE(notified.size(), 1);
        QCOMPARE(notified[0][0].toString(), QStringLiteral("“Night” is saved but not running yet"));
        QTRY_VERIFY(app.shows("differ from the ones saved"));
        grab(app.window, "saved-not-running");
    }

    void unwritableSettingsAreExplained()
    {
        if (geteuid() == 0)
            QSKIP("root can write anywhere");
        NightApp app(m_dir, "d9.ini");
        const auto restore = qScopeGuard([&app] { app.setWritable(true); });
        QVERIFY(app.start());
        app.drafts.edit(app.night, louderCurves());
        app.setWritable(false);
        app.click(app.button("Save"));
        QVERIFY(app.shows("could not be saved"));
        QVERIFY(app.button("Save")->isEnabled());
        QCOMPARE(app.chart()->curves(), louderCurves());
        QCOMPARE(app.daemon.changes, QByteArrayList());

        // Quitting must not lose it either, even if nobody is looking at the window
        app.window.hide();
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);
        app.quit.request();
        app.answer("Save");
        QTest::qWait(50);
        QCOMPARE(confirmed.size(), 0);
        QVERIFY(app.window.isVisible());
        QVERIFY(app.shows("could not be saved"));
        QVERIFY(app.drafts.has(app.night));

        app.setWritable(true);
        app.click(app.button("Save"));
        QVERIFY(!app.shows("could not be saved"));
        QVERIFY(app.settle());
    }

    void activeProfileCannotBeDeleted()
    {
        NightApp app(m_dir, "da.ini");
        QVERIFY(app.start());
        const auto remove = [&app]() -> QAction * {
            for (QAction *action : app.window.findChildren<QAction *>()) {
                if (action->text().startsWith(QStringLiteral("Delete")))
                    return action;
            }
            return nullptr;
        };
        QVERIFY(!remove()->isEnabled());
        QCOMPARE(remove()->text(), QStringLiteral("Delete (apply another profile first)"));

        app.list()->setCurrentRow(app.list()->count() - 1);
        QVERIFY(remove()->isEnabled());
        QCOMPARE(remove()->text(), QStringLiteral("Delete…"));

        // It becomes active while the question is open
        QTimer::singleShot(0, &app.window, [&app] {
            app.daemon.active = "mode=3 profile=" + app.day.toLatin1();
            QVERIFY(app.poll());
            app.answer("Delete");
        });
        remove()->trigger();
        QVERIFY(app.store.profile(app.day));
        QVERIFY(app.shows("“Day” is active now, so it was not deleted"));
        QVERIFY(!remove()->isEnabled());
    }

    void quittingWithoutDraftsAsksNothing()
    {
        NightApp app(m_dir, "db.ini");
        QVERIFY(app.start());
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);
        trayAction(app.tray, QStringLiteral("Quit"))->trigger();
        QCOMPARE(confirmed.size(), 1);
        app.window.close(); // There is no tray here, so this quits
        QCOMPARE(confirmed.size(), 2);
        QVERIFY(!app.question());
    }

    void quittingWithDraftsAsksOnce()
    {
        NightApp app(m_dir, "dc.ini");
        QVERIFY(app.start());
        app.drafts.edit(app.night, louderCurves());
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);

        app.window.close();
        QVERIFY(app.window.isVisible());
        QMessageBox *question = app.question();
        QVERIFY(question);
        QVERIFY(question->text().contains(QStringLiteral("“Night”")));
        grab(*question, "quit");
        app.window.close();
        trayAction(app.tray, QStringLiteral("Quit"))->trigger();
        QCOMPARE(app.question(), question);
        app.answer("Cancel");
        QVERIFY(!app.question());
        QCOMPARE(confirmed.size(), 0);
        QVERIFY(app.drafts.has(app.night));

        app.window.hide();
        trayAction(app.tray, QStringLiteral("Quit"))->trigger();
        QVERIFY(app.question() && app.question()->isVisible());
        QTest::keyClick(app.question(), Qt::Key_Escape);
        QCOMPARE(confirmed.size(), 0);

        trayAction(app.tray, QStringLiteral("Quit"))->trigger();
        app.answer("Discard");
        QCOMPARE(confirmed.size(), 1);
        QCOMPARE(app.store.profile(app.night)->curves, defaultFanCurves());
        QCOMPARE(app.daemon.changes, QByteArrayList());
    }

    void quittingWithSaveWaitsForTheDriver()
    {
        NightApp app(m_dir, "dd.ini");
        QVERIFY(app.start());
        app.drafts.edit(app.night, louderCurves());
        app.drafts.edit(app.day, louderCurves());
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);
        app.quit.request();
        app.answer("Save");
        QCOMPARE(app.store.profile(app.night)->curves, louderCurves());
        QCOMPARE(app.store.profile(app.day)->curves, louderCurves());
        QCOMPARE(confirmed.size(), 0);
        app.quit.request(); // Impatient
        QTRY_COMPARE(confirmed.size(), 1);
        QCOMPARE(app.daemon.changes,
            QByteArrayList { profileCommand(app.night, louderCurves()).toLatin1() });
        QVERIFY(!app.question());
    }

    void quittingSaysWhatIsSavedButNotRunning()
    {
        NightApp app(m_dir, "de.ini");
        QVERIFY(app.start());
        app.daemon.change = "ERR cooler not connected";
        app.drafts.edit(app.night, louderCurves());
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);
        app.quit.request();
        app.answer("Save");
        QTRY_VERIFY(app.question());
        QVERIFY(app.question()->text().contains(QStringLiteral("saved but not running yet")));
        grab(*app.question(), "quit-not-running");
        app.answer("Cancel");
        QCOMPARE(confirmed.size(), 0);
        // By now everything is saved
        app.quit.request();
        QCOMPARE(confirmed.size(), 1);
    }

    void loggingOutNeitherAsksNorSaves()
    {
        NightApp app(m_dir, "df.ini");
        QVERIFY(app.start());
        app.drafts.edit(app.night, louderCurves());
        QSignalSpy confirmed(&app.quit, &QuitController::confirmed);

        // The desktop closes the windows
        app.sessionEnds = true;
        app.window.close();
        QCOMPARE(confirmed.size(), 1);
        QVERIFY(!app.question());

        // Or it ends the app as a whole, whatever is open
        app.sessionEnds = false;
        app.quit.request();
        QVERIFY(app.question());
        QEvent quit(QEvent::Quit);
        QCoreApplication::sendEvent(qApp, &quit);
        QCOMPARE(confirmed.size(), 2);
        QVERIFY(quit.isAccepted());
        QVERIFY(!app.question());
        QCOMPARE(app.store.profile(app.night)->curves, defaultFanCurves());
        QCOMPARE(app.daemon.changes, QByteArrayList());
    }
};

QTEST_MAIN(TestUi)
#include "tst_ui.moc"

#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "core/Session.h"
#include "core/SingleInstance.h"
#include "ui/MainWindow.h"
#include "ui/QuitController.h"
#include "ui/Theme.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QEventLoop>
#include <QIcon>
#include <QSystemTrayIcon>

using namespace coreliquid;

namespace {

constexpr std::chrono::seconds kLongestWaitForTray { 10 };

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QCoreApplication::setOrganizationName(QStringLiteral("coreliquid"));
    QCoreApplication::setApplicationName(QStringLiteral("coreliquid-ui"));
    QCoreApplication::setApplicationVersion(QStringLiteral(CORELIQUID_UI_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("coreliquid-ui"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/coreliquid.svg")));
    // The tray keeps the app alive; QuitController ends it
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption minimized(
        QStringLiteral("minimized"), QCoreApplication::translate("main", "Start in the tray."));
    parser.addOption(minimized);
    parser.process(app);

    SingleInstance instance(defaultInstanceName());
    if (!instance.claim())
        return 0;

    // Opening the window is for when there is no tray, not for when it is a little late
    bool startHidden = parser.isSet(minimized);
    if (startHidden) {
        QEventLoop loop;
        QObject::connect(&instance, &SingleInstance::showRequested, &loop, [&] {
            startHidden = false;
            loop.quit();
        });
        waitForTray(loop, kLongestWaitForTray);
    }

    const Theme theme;
    DriverClient client;
    DriverState driver(&client);
    ServiceControl service;
    ProfileStore store;
    ProfileDrafts drafts(&store);
    ProfileController controller(&driver, &store, &drafts);
    ProblemMonitor problems(&driver);

    QObject::connect(&driver, &DriverState::pollFailed, &service, &ServiceControl::refresh);
    QObject::connect(
        &service, &ServiceControl::unitStateChanged, &driver, &DriverState::setUnitState);

    MainWindow window(&driver, &service, &store, &drafts, &controller, &problems);
    TrayController tray(&driver, &store, &drafts, &controller, &problems);
    QuitController quit(&drafts, &controller, &window, isSessionEnding);
    QObject::connect(
        &tray, &TrayController::showWindowRequested, &window, &MainWindow::showAndRaise);
    QObject::connect(&instance, &SingleInstance::showRequested, &window, &MainWindow::showAndRaise);

    QObject::connect(&tray, &TrayController::quitRequested, &quit, &QuitController::request);
    // Not quit(), which would close the window and ask again
    QObject::connect(
        &quit, &QuitController::confirmed, &app, [] { QCoreApplication::exit(); },
        Qt::QueuedConnection);

    if (!startHidden || !QSystemTrayIcon::isSystemTrayAvailable())
        window.show();

    driver.start();
    return app.exec();
}

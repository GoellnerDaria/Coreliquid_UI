#include "core/DriverClient.h"
#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "core/SingleInstance.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QSystemTrayIcon>

using namespace coreliquid;

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QCoreApplication::setOrganizationName(QStringLiteral("coreliquid"));
    QCoreApplication::setApplicationName(QStringLiteral("coreliquid-ui"));
    QCoreApplication::setApplicationVersion(QStringLiteral(CORELIQUID_UI_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("coreliquid-ui"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/coreliquid.svg")));
    // The tray keeps the app alive; MainWindow quits explicitly when it should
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

    const Theme theme;
    DriverClient client;
    DriverState driver(&client);
    ServiceControl service;
    ProfileStore store;
    ProfileController controller(&driver, &store);
    ProblemMonitor problems(&driver);

    QObject::connect(&driver, &DriverState::pollFailed, &service, &ServiceControl::refresh);
    QObject::connect(
        &service, &ServiceControl::unitStateChanged, &driver, &DriverState::setUnitState);

    MainWindow window(&driver, &service, &store, &controller, &problems);
    TrayController tray(&driver, &store, &controller, &problems);
    QObject::connect(
        &tray, &TrayController::showWindowRequested, &window, &MainWindow::showAndRaise);
    QObject::connect(&instance, &SingleInstance::showRequested, &window, &MainWindow::showAndRaise);

    if (!parser.isSet(minimized) || !QSystemTrayIcon::isSystemTrayAvailable())
        window.show();

    driver.start();
    return app.exec();
}

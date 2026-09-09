#include "ui/MainWindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QCoreApplication::setOrganizationName(QStringLiteral("coreliquid"));
    QCoreApplication::setApplicationName(QStringLiteral("coreliquid-ui"));
    QCoreApplication::setApplicationVersion(QStringLiteral(CORELIQUID_UI_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("coreliquid-ui"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/coreliquid.svg")));

    coreliquid::MainWindow window;
    window.show();

    return app.exec();
}

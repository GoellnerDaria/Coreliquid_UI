#include "core/Autostart.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace coreliquid {

namespace {

    /// An argument of the Exec key, in double quotes. Desktop Entry Specification, "The Exec
    /// key".
    QString quotedForExec(QString argument)
    {
        for (QChar special : QStringLiteral("\\\"`$"))
            argument.replace(special, QLatin1Char('\\') + QString(special));
        argument.replace(QLatin1Char('%'), QLatin1String("%%"));
        // The whole value is a string too, which has its own escapes
        argument.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
        return QLatin1Char('"') + argument + QLatin1Char('"');
    }

} // namespace

QString autostartFilePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/autostart/coreliquid-ui.desktop");
}

bool isAutostartEnabled()
{
    QFile file(autostartFilePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    // Some desktops turn an entry off without removing it
    const QList<QByteArray> lines = file.readAll().split('\n');
    return !lines.contains("Hidden=true") && !lines.contains("X-GNOME-Autostart-enabled=false");
}

bool setAutostartEnabled(bool enabled, const QString &executable)
{
    const QString path = autostartFilePath();
    if (!enabled)
        return !QFile::exists(path) || QFile::remove(path);

    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    const QString entry = QStringLiteral("[Desktop Entry]\n"
                                         "Type=Application\n"
                                         "Name=CoreLiquid\n"
                                         "Exec=%1 --minimized\n"
                                         "Icon=coreliquid\n"
                                         "Terminal=false\n"
                                         "X-GNOME-Autostart-enabled=true\n")
                              .arg(quotedForExec(executable));
    file.write(entry.toUtf8());
    return file.commit();
}

} // namespace coreliquid

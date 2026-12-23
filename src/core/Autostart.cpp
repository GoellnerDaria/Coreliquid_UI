#include "core/Autostart.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace coreliquid {

QString autostartFilePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/autostart/coreliquid-ui.desktop");
}

bool isAutostartEnabled()
{
    return QFile::exists(autostartFilePath());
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
    // The Exec key quotes with double quotes, escaping these inside them
    QString quoted = executable;
    quoted.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    quoted.replace(QLatin1Char('"'), QLatin1String("\\\""));
    quoted.replace(QLatin1Char('$'), QLatin1String("\\$"));
    quoted.replace(QLatin1Char('`'), QLatin1String("\\`"));
    const QString entry = QStringLiteral("[Desktop Entry]\n"
                                         "Type=Application\n"
                                         "Name=CoreLiquid\n"
                                         "Exec=\"%1\" --minimized\n"
                                         "Icon=coreliquid\n"
                                         "Terminal=false\n"
                                         "X-GNOME-Autostart-enabled=true\n")
                              .arg(quoted);
    file.write(entry.toUtf8());
    return file.commit();
}

} // namespace coreliquid

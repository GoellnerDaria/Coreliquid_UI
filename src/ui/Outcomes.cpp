#include "ui/Outcomes.h"

#include "core/ProfileStore.h"

#include <QCoreApplication>

namespace coreliquid {

namespace {

    QString tr(const char *text)
    {
        return QCoreApplication::translate("Outcomes", text);
    }

} // namespace

QString applyFailedTitle(const QString &profileName, bool justSaved)
{
    return (justSaved ? tr("%1 is saved but not running yet") : tr("Could not apply %1"))
        .arg(quotedName(profileName));
}

QString applyFailedText(const QString &profileName, const QString &reason, bool justSaved)
{
    return tr("%1: %2").arg(applyFailedTitle(profileName, justSaved), reason);
}

QString notSavedByDriverText(const QString &profileName)
{
    return tr("%1 is active, but the driver could not save it. It will be lost when the "
              "driver or the computer restarts. Check that the disk is not full, then "
              "apply it again.")
        .arg(quotedName(profileName));
}

} // namespace coreliquid

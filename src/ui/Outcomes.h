#pragma once

// What came of applying a profile, as text for wherever the user is looking.

#include <QString>

namespace coreliquid {

/// Without the reason, as a title.
QString applyFailedTitle(const QString &profileName, bool justSaved);
QString applyFailedText(const QString &profileName, const QString &reason, bool justSaved);
QString notSavedByDriverText(const QString &profileName);

} // namespace coreliquid

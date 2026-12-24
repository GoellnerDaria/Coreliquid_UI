#include "ui/ProfileActions.h"

#include "core/ProfileStore.h"

#include <QInputDialog>
#include <QMessageBox>

namespace coreliquid {

ProfileActions::ProfileActions(ProfileStore *store, QWidget *window)
    : QObject(window)
    , m_store(store)
    , m_window(window)
{
}

void ProfileActions::create()
{
    const QString name = QInputDialog::getText(m_window, tr("New profile"), tr("Name:"));
    if (!name.trimmed().isEmpty())
        emit created(m_store->create(name, defaultFanCurves()));
}

void ProfileActions::duplicate(const QString &id)
{
    const std::optional<Profile> profile = m_store->profile(id);
    if (!profile)
        return;
    const QString name = QInputDialog::getText(m_window, tr("Duplicate profile"), tr("Name:"),
        QLineEdit::Normal, tr("%1 copy").arg(profile->name));
    if (!name.trimmed().isEmpty())
        emit created(m_store->duplicate(id, name));
}

void ProfileActions::rename(const QString &id)
{
    const std::optional<Profile> profile = m_store->profile(id);
    if (!profile)
        return;
    const QString name = QInputDialog::getText(
        m_window, tr("Rename profile"), tr("Name:"), QLineEdit::Normal, profile->name);
    if (!name.trimmed().isEmpty())
        m_store->rename(id, name);
}

void ProfileActions::remove(const QString &id)
{
    const std::optional<Profile> profile = m_store->profile(id);
    if (!profile)
        return;
    const auto answer = QMessageBox::question(m_window, tr("Delete profile"),
        tr("Delete “%1”? This cannot be undone.").arg(profile->name));
    if (answer == QMessageBox::Yes)
        m_store->remove(id);
}

} // namespace coreliquid

#include "ui/ProfileActions.h"

#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"

#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>

namespace coreliquid {

ProfileActions::ProfileActions(
    ProfileStore *store, ProfileDrafts *drafts, ProfileController *controller, QWidget *window)
    : QObject(window)
    , m_store(store)
    , m_drafts(drafts)
    , m_controller(controller)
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
    const QString label = profile->isCustom()
        ? tr("Name:")
        : tr("The curves of the copy are approximate, and raised where custom\n"
             "profiles need more speed. Nothing is applied yet.\n\nName:");
    const QString name = QInputDialog::getText(m_window, tr("Duplicate profile"), label,
        QLineEdit::Normal, tr("%1 copy").arg(profile->name));
    if (!name.trimmed().isEmpty())
        emit created(m_drafts->duplicate(id, name));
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
    QMessageBox question(m_window);
    question.setWindowTitle(tr("Delete profile"));
    question.setTextFormat(Qt::PlainText);
    question.setText(tr("Delete %1? This cannot be undone.").arg(quotedName(profile->name)));
    const QAbstractButton *confirm = question.addButton(tr("Delete"), QMessageBox::AcceptRole);
    question.setDefaultButton(question.addButton(QMessageBox::Cancel));
    question.exec();
    if (question.clickedButton() != confirm)
        return;
    // Something else can have applied it while the question was open
    if (m_controller->canDelete(id))
        m_store->remove(id);
    else
        emit notDeleted(profile->name);
}

} // namespace coreliquid

#include "ui/ProfileList.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"

#include <QGridLayout>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace coreliquid {

ProfileList::ProfileList(
    DriverState *driver, ProfileStore *store, ProfileController *controller, QWidget *parent)
    : QWidget(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
    , m_list(new QListWidget(this))
    , m_new(new QPushButton(tr("New"), this))
    , m_duplicate(new QPushButton(tr("Duplicate"), this))
    , m_rename(new QPushButton(tr("Rename"), this))
    , m_delete(new QPushButton(tr("Delete"), this))
{
    m_list->setMaximumWidth(220);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] {
        if (m_rebuilding)
            return;
        m_selectActive = false;
        refreshButtons();
        emit selectionChanged(selectedId());
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this,
        [this] { emit applyRequested(selectedId()); });
    connect(m_new, &QPushButton::clicked, this, &ProfileList::newRequested);
    connect(m_duplicate, &QPushButton::clicked, this,
        [this] { emit duplicateRequested(selectedId()); });
    connect(m_rename, &QPushButton::clicked, this, [this] { emit renameRequested(selectedId()); });
    connect(m_delete, &QPushButton::clicked, this, [this] { emit deleteRequested(selectedId()); });

    auto *buttons = new QGridLayout;
    buttons->addWidget(m_new, 0, 0);
    buttons->addWidget(m_duplicate, 0, 1);
    buttons->addWidget(m_rename, 1, 0);
    buttons->addWidget(m_delete, 1, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_list, 1);
    layout->addLayout(buttons);

    connect(driver, &DriverState::capsChanged, this, &ProfileList::refreshButtons);
    connect(store, &ProfileStore::changed, this, &ProfileList::rebuild);
    connect(controller, &ProfileController::stateChanged, this, &ProfileList::rebuild);
    rebuild();
}

QString ProfileList::selectedId() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void ProfileList::select(const QString &id)
{
    for (int row = 0; row < m_list->count(); ++row) {
        if (m_list->item(row)->data(Qt::UserRole).toString() == id)
            m_list->setCurrentRow(row);
    }
}

void ProfileList::rebuild()
{
    const QString before = selectedId();
    const QString active = m_controller->activeId();
    const QString selected = m_selectActive && !active.isEmpty() ? active : before;
    m_selectActive = m_selectActive && active.isEmpty();

    m_rebuilding = true;
    m_list->clear();
    int row = 0;
    const QVector<Profile> profiles = m_store->profiles();
    for (int i = 0; i < profiles.size(); ++i) {
        const Profile &profile = profiles[i];
        auto *item = new QListWidgetItem(profile.name, m_list);
        item->setData(Qt::UserRole, profile.id);
        if (profile.id == active) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
        if (profile.id == selected)
            row = i;
    }
    m_list->setCurrentRow(row);
    m_rebuilding = false;

    refreshButtons();
    if (selectedId() != before)
        emit selectionChanged(selectedId());
}

void ProfileList::refreshButtons()
{
    const std::optional<Profile> profile = m_store->profile(selectedId());
    const bool custom = profile && profile->isCustom();
    m_new->setEnabled(m_driver->caps().curves);
    m_duplicate->setEnabled(custom && m_driver->caps().curves);
    m_rename->setEnabled(custom);
    m_delete->setEnabled(custom);
}

} // namespace coreliquid

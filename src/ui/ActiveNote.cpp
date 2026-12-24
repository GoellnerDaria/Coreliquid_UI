#include "ui/ActiveNote.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace coreliquid {

ActiveNote::ActiveNote(
    DriverState *driver, ProfileStore *store, ProfileController *controller, QWidget *parent)
    : QWidget(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
    , m_text(new QLabel(this))
    , m_add(new QPushButton(tr("Add to my profiles"), this))
    , m_applySaved(new QPushButton(tr("Apply saved version"), this))
{
    m_text->setWordWrap(true);
    connect(m_add, &QPushButton::clicked, this, &ActiveNote::addRequested);
    connect(m_applySaved, &QPushButton::clicked, this,
        [this] { m_controller->apply(m_controller->activeId()); });

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_text, 1);
    layout->addWidget(m_add);
    layout->addWidget(m_applySaved);

    connect(driver, &DriverState::statusChanged, this, &ActiveNote::refresh);
    connect(driver, &DriverState::healthChanged, this, &ActiveNote::refresh);
    connect(controller, &ProfileController::stateChanged, this, &ActiveNote::refresh);
    refresh();
}

void ActiveNote::refresh()
{
    const bool unknown = m_controller->isActiveUnknown() && !m_driver->isOutdated();
    const bool differ = m_controller->curvesDiffer();
    m_text->setText(unknown ? tr("The active profile is not one of yours.")
                            : tr("The curves running now differ from the ones saved in “%1”.")
                                  .arg(m_controller->activeName()));
    m_add->setVisible(unknown);
    m_add->setEnabled(m_controller->canAddActive());
    m_applySaved->setVisible(differ);
    const std::optional<Profile> saved = m_store->profile(m_controller->activeId());
    m_applySaved->setEnabled(saved && m_controller->cannotApplyReason(*saved).isEmpty());
    setVisible(unknown || differ);
}

} // namespace coreliquid

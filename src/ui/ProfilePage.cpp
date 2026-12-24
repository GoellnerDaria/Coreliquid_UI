#include "ui/ProfilePage.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "ui/CurveEditor.h"
#include "ui/ElidedLabel.h"
#include "ui/Glyph.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

namespace coreliquid {

namespace {

    QString modeDescription(Mode mode)
    {
        switch (mode) {
        case Mode::Silent:
            return ProfilePage::tr("Quietest firmware curve.");
        case Mode::Balance:
            return ProfilePage::tr("Balances noise and cooling.");
        case Mode::Game:
            return ProfilePage::tr("Favours cooling under sustained load.");
        case Mode::Default:
            return ProfilePage::tr("Constant speed.");
        case Mode::Smart:
            return ProfilePage::tr("The cooler's own adaptive curve.");
        case Mode::Customize:
            break;
        }
        return { };
    }

} // namespace

ProfilePage::ProfilePage(
    DriverState *driver, ProfileStore *store, ProfileController *controller, QWidget *parent)
    : QFrame(parent)
    , m_driver(driver)
    , m_store(store)
    , m_controller(controller)
    , m_title(new ElidedLabel(this))
    , m_duplicate(new QPushButton(tr("Duplicate"), this))
    , m_more(new QToolButton(this))
    , m_detail(new QLabel(this))
    , m_editor(new CurveEditor(this))
    , m_curveNote(new QLabel(this))
    , m_apply(new QPushButton(tr("Apply"), this))
{
    setProperty("tone", QStringLiteral("card"));
    QFont titleFont = scaledFont(m_title->font(), 1.4);
    titleFont.setBold(true);
    m_title->setFont(titleFont);

    connect(m_duplicate, &QPushButton::clicked, this, [this] { emit duplicateRequested(m_id); });
    m_more->setIcon(glyphIcon(Glyph::More));
    m_more->setIconSize({ fontMetrics().height(), fontMetrics().height() });
    m_more->setToolTip(tr("More actions"));
    m_more->setAccessibleName(tr("More actions"));
    m_more->setPopupMode(QToolButton::InstantPopup);
    m_more->setFocusPolicy(Qt::StrongFocus);
    auto *menu = new QMenu(m_more);
    menu->addAction(tr("Rename…"), this, [this] { emit renameRequested(m_id); });
    menu->addAction(tr("Delete…"), this, [this] { emit deleteRequested(m_id); });
    m_more->setMenu(menu);
    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(m_title, 1);
    header->addWidget(m_duplicate);
    header->addWidget(m_more);

    m_detail->setProperty("caption", true);
    m_detail->setWordWrap(true);
    m_curveNote->setProperty("caption", true);
    m_curveNote->setWordWrap(true);
    m_curveNote->setText(tr("Custom fan curves are not available yet: the installed driver "
                            "does not support them. The built-in modes still work."));

    connect(m_editor, &CurveEditor::edited, this, [this](const FanCurves &curves) {
        if (m_store->updateCurves(m_id, curves))
            emit curvesEdited();
    });

    m_apply->setProperty("primary", true);
    connect(m_apply, &QPushButton::clicked, this, [this] { m_controller->apply(m_id); });
    auto *applyRow = new QHBoxLayout;
    applyRow->addStretch();
    applyRow->addWidget(m_apply);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 14);
    layout->setSpacing(10);
    layout->addLayout(header);
    layout->addWidget(m_detail);
    layout->addWidget(m_editor, 1);
    layout->addWidget(m_curveNote);
    layout->addStretch();
    layout->addLayout(applyRow);

    // A STATUS can settle the outcome of an apply, or reveal an outside change
    connect(driver, &DriverState::statusChanged, this, &ProfilePage::refreshApply);
    connect(driver, &DriverState::statusChanged, this, &ProfilePage::refreshTemperature);
    connect(driver, &DriverState::capsChanged, this, &ProfilePage::refresh);
    connect(driver, &DriverState::healthChanged, this, &ProfilePage::refresh);
    connect(store, &ProfileStore::changed, this, &ProfilePage::refresh);
    connect(controller, &ProfileController::stateChanged, this, &ProfilePage::refreshApply);
    refresh();
}

void ProfilePage::setProfile(const QString &id)
{
    // What isn't finished belongs to the profile shown until now
    if (id != m_id)
        m_editor->cancelEdit();
    m_id = id;
    refresh();
}

void ProfilePage::refresh()
{
    const std::optional<Profile> profile = m_store->profile(m_id);
    const bool curvesSupported = m_driver->caps().curves;
    const bool custom = profile && profile->isCustom();

    m_editor->setVisible(custom);
    m_editor->setReadOnly(!curvesSupported);
    // Until connected, what the driver supports isn't known. The banner covers an old one.
    m_curveNote->setVisible(
        !custom && m_driver->isConnected() && !m_driver->isOutdated() && !curvesSupported);

    m_title->setText(profile ? profile->name : QString());
    m_duplicate->setVisible(custom);
    m_duplicate->setEnabled(curvesSupported);
    m_more->setVisible(custom);

    if (custom) {
        m_editor->setCurves(*profile->curves);
        m_detail->setText(curvesSupported
                ? tr("Drag a point, or move it with the arrow keys and choose another with Page "
                     "Up and Page Down. Changes are saved automatically; press Apply to send "
                     "them to the cooler.")
                : readOnlyReason());
    }
    else if (profile) {
        m_detail->setText(modeDescription(profile->mode));
    }
    refreshTemperature();
    refreshApply();
}

QString ProfilePage::readOnlyReason() const
{
    if (!m_driver->isConnected())
        return tr("Read-only until the driver is connected.");
    return m_driver->isOutdated()
        ? tr("Read-only: please update the driver to use custom fan curves.")
        : tr("Read-only: the installed driver does not support custom fan curves. The built-in "
             "modes still work.");
}

void ProfilePage::refreshTemperature()
{
    // The last reading is out of date while the driver can't be reached
    const std::optional<DriverStatus> &status = m_driver->status();
    m_editor->setTemperature(
        m_driver->isConnected() && status ? status->temperature : std::nullopt);
}

void ProfilePage::refreshApply()
{
    const std::optional<Profile> profile = m_store->profile(m_id);
    const QString reason = profile ? m_controller->cannotApplyReason(*profile) : QString();
    const bool enabled = profile && reason.isEmpty();
    // It is disabled while a profile is being applied, and the focus would be lost each time
    if (!enabled && m_apply->hasFocus())
        m_focusApplyAgain = m_controller->isApplying();
    m_apply->setEnabled(enabled);
    if (enabled && std::exchange(m_focusApplyAgain, false))
        m_apply->setFocus();
    m_apply->setToolTip(reason);
}

} // namespace coreliquid

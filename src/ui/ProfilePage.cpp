#include "ui/ProfilePage.h"

#include "core/BuiltinCurves.h"
#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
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

ProfilePage::ProfilePage(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
    ProfileController *controller, QWidget *parent)
    : QFrame(parent)
    , m_driver(driver)
    , m_store(store)
    , m_drafts(drafts)
    , m_controller(controller)
    , m_title(new ElidedLabel(this))
    , m_duplicate(new QPushButton(tr("Duplicate"), this))
    , m_more(new QToolButton(this))
    , m_detail(new QLabel(this))
    , m_editor(new CurveEditor(this))
    , m_curveNote(new QLabel(this))
    , m_discard(new QPushButton(tr("Discard"), this))
    , m_save(new QPushButton(tr("Save"), this))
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
    m_delete = menu->addAction(QString(), this, [this] { emit deleteRequested(m_id); });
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

    connect(m_editor, &CurveEditor::edited, this,
        [this](const FanCurves &curves) { m_drafts->edit(m_id, curves); });
    connect(m_editor, &CurveEditor::entryChanged, this, &ProfilePage::refreshActions);

    // A click takes the focus from a value being typed, which finishes it. Assistive
    // technology can press a button without that.
    connect(m_discard, &QPushButton::clicked, this, [this] {
        m_editor->cancelEdit();
        m_drafts->discard(m_id);
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        finishEdit();
        m_controller->save(m_id);
    });
    m_apply->setProperty("primary", true);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        finishEdit();
        m_controller->saveAndApply(m_id);
    });
    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(8);
    actionRow->addStretch();
    actionRow->addWidget(m_discard);
    actionRow->addWidget(m_save);
    actionRow->addWidget(m_apply);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 14);
    layout->setSpacing(10);
    layout->addLayout(header);
    layout->addWidget(m_detail);
    layout->addWidget(m_editor, 1);
    layout->addWidget(m_curveNote);
    layout->addStretch();
    layout->addLayout(actionRow);

    // A STATUS can settle the outcome of an apply, or reveal an outside change
    connect(driver, &DriverState::statusChanged, this, &ProfilePage::refreshActions);
    connect(driver, &DriverState::statusChanged, this, &ProfilePage::refreshTemperature);
    connect(driver, &DriverState::capsChanged, this, &ProfilePage::refresh);
    connect(driver, &DriverState::healthChanged, this, &ProfilePage::refresh);
    connect(store, &ProfileStore::changed, this, &ProfilePage::refresh);
    connect(drafts, &ProfileDrafts::changed, this, &ProfilePage::refresh);
    connect(controller, &ProfileController::stateChanged, this, &ProfilePage::refreshActions);
    refresh();
}

void ProfilePage::setProfile(const QString &id)
{
    if (id != m_id)
        finishEdit();
    m_id = id;
    refresh();
}

void ProfilePage::finishEdit()
{
    m_editor->finishEdit();
}

void ProfilePage::refresh()
{
    const std::optional<Profile> profile = m_store->profile(m_id);
    const bool curvesSupported = m_driver->caps().curves;
    const bool custom = profile && profile->isCustom();
    const std::optional<FanCurves> curves = !profile ? std::nullopt
        : custom                                     ? m_drafts->curves(m_id)
                                                     : builtinCurves(profile->mode);

    m_editor->setVisible(curves.has_value());
    m_editor->setReadOnly(!custom || !curvesSupported);
    m_editor->setApproximate(!custom);
    if (curves)
        m_editor->setCurves(*curves);
    const QString note = profile && !custom ? curveNote(*profile) : QString();
    m_curveNote->setText(note);
    m_curveNote->setVisible(!note.isEmpty());

    m_title->setText(profile ? profile->name : QString());
    m_duplicate->setVisible(curves.has_value());
    m_duplicate->setEnabled(curvesSupported);
    m_more->setVisible(custom);

    if (custom) {
        m_detail->setText(curvesSupported
                ? tr("Drag a point, or move it with the arrow keys and choose another with Page "
                     "Up and Page Down. Changes count only once you save or apply them. Saving "
                     "the active profile also applies it.")
                : readOnlyReason());
    }
    else if (profile) {
        m_detail->setText(curves ? tr("%1 The chart is approximate: it is traced from pictures of "
                                      "MSI's own software.")
                                       .arg(modeDescription(profile->mode))
                                 : modeDescription(profile->mode));
    }
    refreshTemperature();
    refreshActions();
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

QString ProfilePage::curveNote(const Profile &builtin) const
{
    if (m_driver->caps().curves)
        return { };
    if (m_driver->isConnected() && !m_driver->isOutdated())
        return tr("Custom fan curves are not available yet: the installed driver does not support "
                  "them. The built-in modes still work.");
    // Without a copy to make there is nothing to explain, the banner says the rest
    if (!builtinCurves(builtin.mode))
        return { };
    return m_driver->isOutdated()
        ? tr("To duplicate this mode, please update the driver to use custom fan curves.")
        : tr("This mode can't be duplicated until the driver is connected.");
}

void ProfilePage::refreshTemperature()
{
    // The last reading is out of date while the driver can't be reached
    const std::optional<DriverStatus> &status = m_driver->status();
    m_editor->setTemperature(
        m_driver->isConnected() && status ? status->temperature : std::nullopt);
}

void ProfilePage::refreshActions()
{
    const std::optional<Profile> profile = m_store->profile(m_id);
    const QString reason = profile ? m_controller->cannotApplyReason(*profile) : QString();
    const bool enabled = profile && reason.isEmpty();
    // It is disabled while a profile is being applied, and the focus would be lost each time
    if (!enabled && m_apply->hasFocus())
        m_focusApplyAgain = m_controller->isApplying();
    const bool custom = profile && profile->isCustom();
    const bool unsaved = m_drafts->has(m_id) || (custom && m_editor->hasUnfinishedEntry());
    m_apply->setText(unsaved ? tr("Save and apply") : tr("Apply"));
    m_apply->setEnabled(enabled);
    if (enabled && std::exchange(m_focusApplyAgain, false))
        m_apply->setFocus();
    m_apply->setToolTip(reason);

    // Qt would pass the focus on to Apply, where pressing Space once more does something else
    if (!unsaved && (m_save->hasFocus() || m_discard->hasFocus()))
        m_editor->focusChart();
    for (QPushButton *button : { m_discard, m_save }) {
        button->setVisible(custom);
        button->setEnabled(unsaved);
    }
    // In the text, as a disabled entry can't be reached for a tooltip by keyboard
    const bool canDelete = m_controller->canDelete(m_id);
    m_delete->setText(canDelete ? tr("Delete…")
            : m_controller->isActiveKnown()
            ? tr("Delete (apply another profile first)")
            : tr("Delete (the driver must first say what is active)"));
    m_delete->setEnabled(canDelete);
}

} // namespace coreliquid

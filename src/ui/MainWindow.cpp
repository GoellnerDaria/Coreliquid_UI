#include "ui/MainWindow.h"

#include "core/Autostart.h"
#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/CurveChart.h"
#include "ui/ErrorBanner.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>

namespace coreliquid {

namespace {

    const auto kCloseToTrayKey = QStringLiteral("window/closeToTray");

    // systemd returns before the daemon has opened its socket
    constexpr int kPollAfterServiceActionMs = 700;

    QString modeDescription(Mode mode)
    {
        switch (mode) {
        case Mode::Silent:
            return QCoreApplication::translate("MainWindow", "Quietest firmware curve.");
        case Mode::Balance:
            return QCoreApplication::translate("MainWindow", "Balances noise and cooling.");
        case Mode::Game:
            return QCoreApplication::translate(
                "MainWindow", "Favours cooling under sustained load.");
        case Mode::Default:
            return QCoreApplication::translate("MainWindow", "Constant speed.");
        case Mode::Smart:
            return QCoreApplication::translate("MainWindow", "The cooler's own adaptive curve.");
        case Mode::Customize:
            break;
        }
        return { };
    }

} // namespace

MainWindow::MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
    ProfileController *controller, ProblemMonitor *problems, QWidget *parent)
    : QMainWindow(parent)
    , m_driver(driver)
    , m_service(service)
    , m_store(store)
    , m_controller(controller)
    , m_problems(problems)
{
    setWindowTitle(tr("CoreLiquid"));
    buildUi();

    connect(driver, &DriverState::statusChanged, this, &MainWindow::refreshReadings);
    connect(driver, &DriverState::capsChanged, this, &MainWindow::refreshSelection);
    connect(driver, &DriverState::healthChanged, this, &MainWindow::refreshAll);
    connect(store, &ProfileStore::changed, this, &MainWindow::refreshAll);
    connect(controller, &ProfileController::stateChanged, this, &MainWindow::refreshAll);
    connect(problems, &ProblemMonitor::changed, this, &MainWindow::refreshProblems);
    connect(controller, &ProfileController::applyFailed, this,
        [this](const QString &name, const QString &reason) {
            showNotice(tr("Could not apply “%1”: %2").arg(name, reason));
        });
    connect(controller, &ProfileController::notSavedByDriver, this, [this](const QString &name) {
        showNotice(tr("“%1” is active, but the driver could not save it. It will be lost when the "
                      "driver or the computer restarts. Check that the disk is not full, then "
                      "apply it again.")
                .arg(name));
    });
    connect(controller, &ProfileController::activeAdded, this, &MainWindow::select);
    connect(controller, &ProfileController::addFailed, this, [this](const QString &reason) {
        showNotice(tr("Could not add the active profile: %1").arg(reason));
    });
    // The tray can apply a profile too, and what is shown is about the last attempt
    connect(controller, &ProfileController::stateChanged, this, [this] {
        if (m_controller->isApplying())
            showNotice({ });
    });

    connect(m_banner, &ErrorBanner::startRequested, service, &ServiceControl::start);
    connect(m_banner, &ErrorBanner::restartRequested, service, &ServiceControl::restart);
    connect(service, &ServiceControl::actionStarted, this, [this] {
        m_banner->setBusy(true);
        showNotice({ });
    });
    connect(service, &ServiceControl::actionFinished, this, [this](const QString &error) {
        m_banner->setBusy(false);
        if (error.isEmpty())
            QTimer::singleShot(kPollAfterServiceActionMs, m_driver, &DriverState::pollNow);
        else
            showNotice(tr("The service could not be changed: %1").arg(error));
    });

    refreshProblems();
    refreshAll();
}

void MainWindow::buildUi()
{
    m_banner = new ErrorBanner(this);
    m_problemLayout = new QVBoxLayout;

    m_temperature = new QLabel(this);
    QFont big = m_temperature->font();
    big.setPointSizeF(big.pointSizeF() * 2.4);
    big.setBold(true);
    m_temperature->setFont(big);
    m_active = new QLabel(this);
    m_speeds = new QLabel(this);
    m_speeds->setWordWrap(true);
    m_notice = new QLabel(this);
    m_notice->setWordWrap(true);
    m_notice->setStyleSheet(QStringLiteral("color: rgb(220, 60, 60);"));
    m_notice->hide();

    m_activeNote = new QLabel(this);
    m_activeNote->setWordWrap(true);
    m_addActive = new QPushButton(tr("Add to my profiles"), this);
    connect(m_addActive, &QPushButton::clicked, this, [this] {
        showNotice({ });
        m_controller->addActive();
    });
    m_applySaved = new QPushButton(tr("Apply saved version"), this);
    connect(m_applySaved, &QPushButton::clicked, this,
        [this] { m_controller->apply(m_controller->activeId()); });
    auto *activeRow = new QHBoxLayout;
    activeRow->addWidget(m_activeNote, 1);
    activeRow->addWidget(m_addActive);
    activeRow->addWidget(m_applySaved);

    auto *readings = new QVBoxLayout;
    readings->addWidget(m_active);
    readings->addWidget(m_speeds);
    auto *header = new QHBoxLayout;
    header->addWidget(m_temperature);
    header->addSpacing(16);
    header->addLayout(readings, 1);

    m_list = new QListWidget(this);
    m_list->setMaximumWidth(220);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] {
        if (!m_refreshingList) {
            m_selectActive = false;
            showNotice({ });
            refreshSelection();
        }
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, &MainWindow::applySelected);

    m_new = new QPushButton(tr("New"), this);
    m_duplicate = new QPushButton(tr("Duplicate"), this);
    m_rename = new QPushButton(tr("Rename"), this);
    m_delete = new QPushButton(tr("Delete"), this);
    connect(m_new, &QPushButton::clicked, this, &MainWindow::createProfile);
    connect(m_duplicate, &QPushButton::clicked, this, &MainWindow::duplicateProfile);
    connect(m_rename, &QPushButton::clicked, this, &MainWindow::renameProfile);
    connect(m_delete, &QPushButton::clicked, this, &MainWindow::deleteProfile);

    auto *listButtons = new QGridLayout;
    listButtons->addWidget(m_new, 0, 0);
    listButtons->addWidget(m_duplicate, 0, 1);
    listButtons->addWidget(m_rename, 1, 0);
    listButtons->addWidget(m_delete, 1, 1);
    auto *left = new QVBoxLayout;
    left->addWidget(m_list, 1);
    left->addLayout(listButtons);

    m_detail = new QLabel(this);
    m_detail->setWordWrap(true);
    m_curveNote = new QLabel(this);
    m_curveNote->setWordWrap(true);

    m_editor = new QWidget(this);
    m_radiator = new CurveChart(FanGroup::Radiator, tr("Radiator fans"), m_editor);
    m_waterblock = new CurveChart(FanGroup::Waterblock, tr("Waterblock fan"), m_editor);
    m_pump = new CurveChart(FanGroup::Pump, tr("Pump"), m_editor);
    auto *charts = new QHBoxLayout(m_editor);
    charts->setContentsMargins(0, 0, 0, 0);
    charts->addWidget(m_radiator);
    charts->addWidget(m_waterblock);
    charts->addWidget(m_pump);
    for (CurveChart *chart : { m_radiator, m_waterblock, m_pump })
        connect(chart, &CurveChart::curveEdited, this, &MainWindow::saveEditedCurves);

    m_apply = new QPushButton(tr("Apply"), this);
    m_apply->setDefault(true);
    connect(m_apply, &QPushButton::clicked, this, &MainWindow::applySelected);
    auto *applyRow = new QHBoxLayout;
    applyRow->addStretch();
    applyRow->addWidget(m_apply);

    auto *right = new QVBoxLayout;
    right->addWidget(m_detail);
    right->addWidget(m_editor, 1);
    right->addWidget(m_curveNote);
    right->addStretch();
    right->addLayout(applyRow);

    auto *body = new QHBoxLayout;
    body->addLayout(left);
    body->addLayout(right, 1);

    m_closeToTray = new QCheckBox(tr("Keep running in the tray when the window is closed"), this);
    m_closeToTray->setChecked(QSettings().value(kCloseToTrayKey, true).toBool());
    connect(m_closeToTray, &QCheckBox::toggled, this,
        [](bool checked) { QSettings().setValue(kCloseToTrayKey, checked); });

    m_autostart = new QCheckBox(tr("Start at login"), this);
    m_autostart->setChecked(isAutostartEnabled());
    connect(m_autostart, &QCheckBox::toggled, this, [this](bool checked) {
        if (setAutostartEnabled(checked, QCoreApplication::applicationFilePath()))
            return;
        showNotice(tr("The login entry could not be changed: %1").arg(autostartFilePath()));
        const QSignalBlocker blocker(m_autostart);
        m_autostart->setChecked(!checked);
    });

    auto *settings = new QHBoxLayout;
    settings->addWidget(m_closeToTray);
    settings->addWidget(m_autostart);
    settings->addStretch();

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->addWidget(m_banner);
    root->addLayout(m_problemLayout);
    root->addLayout(header);
    root->addLayout(activeRow);
    root->addWidget(m_notice);
    root->addLayout(body, 1);
    root->addLayout(settings);
    setCentralWidget(central);
    resize(860, 520);
}

void MainWindow::showAndRaise()
{
    show();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Refusing to close during logout would make the session cancel it
    if (m_closeToTray->isChecked() && QSystemTrayIcon::isSystemTrayAvailable()
        && !qApp->isSavingSession()) {
        hide();
        event->ignore();
        return;
    }
    event->accept();
    QCoreApplication::quit();
}

void MainWindow::refreshAll()
{
    m_banner->showReport(m_driver->health());
    refreshReadings();
    refreshList();
    refreshSelection();
}

void MainWindow::refreshProblems()
{
    qDeleteAll(m_problemBanners);
    m_problemBanners.clear();
    for (Problem problem : m_problems->current()) {
        auto *banner = new ErrorBanner(this);
        banner->showProblem(problem);
        m_problemLayout->addWidget(banner);
        m_problemBanners << banner;
    }
}

void MainWindow::refreshReadings()
{
    const std::optional<DriverStatus> &status = m_driver->status();
    const bool connected = m_driver->isConnected() && status.has_value();

    m_temperature->setText(
        connected && status->temperature ? tr("%1 °C").arg(*status->temperature) : tr("— °C"));

    refreshActive();

    const bool hasSpeeds = connected && status->speeds.has_value();
    m_speeds->setVisible(hasSpeeds);
    if (hasSpeeds) {
        const FanSpeeds &speeds = *status->speeds;
        m_speeds->setText(tr("Pump %1 RPM · Radiator %2 / %3 / %4 RPM · Waterblock %5 RPM")
                .arg(speeds.pump)
                .arg(speeds.fan1)
                .arg(speeds.fan2)
                .arg(speeds.fan3)
                .arg(speeds.waterblock));
    }
    // A STATUS can settle the outcome of an apply, or reveal an outside change
    const std::optional<Profile> selected = m_store->profile(selectedId());
    if (selected) {
        const QString reason = m_controller->cannotApplyReason(*selected);
        m_apply->setEnabled(reason.isEmpty());
        m_apply->setToolTip(reason);
    }
}

void MainWindow::refreshActive()
{
    if (!m_driver->isConnected()) {
        m_active->setText(m_driver->health().title);
    }
    else if (m_controller->isApplying()) {
        const std::optional<Profile> applying = m_store->profile(m_controller->applyingId());
        m_active->setText(tr("Applying %1…").arg(applying ? applying->name : QString()));
    }
    else {
        m_active->setText(tr("Active: %1").arg(m_controller->activeName()));
    }

    const bool unknown = m_controller->isActiveUnknown() && !m_driver->isOutdated();
    const bool differ = m_controller->curvesDiffer();
    m_activeNote->setText(unknown ? tr("The active profile is not one of yours.")
                                  : tr("The curves running now differ from the ones saved in “%1”.")
                                        .arg(m_controller->activeName()));
    m_activeNote->setVisible(unknown || differ);
    m_addActive->setVisible(unknown);
    m_addActive->setEnabled(m_controller->canAddActive());
    m_applySaved->setVisible(differ);
    const std::optional<Profile> saved = m_store->profile(m_controller->activeId());
    m_applySaved->setEnabled(saved && m_controller->cannotApplyReason(*saved).isEmpty());
}

void MainWindow::refreshList()
{
    m_refreshingList = true;
    const QString active = m_controller->activeId();
    const QString selected = m_selectActive && !active.isEmpty() ? active : selectedId();
    m_selectActive = m_selectActive && active.isEmpty();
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
    m_refreshingList = false;
}

QString MainWindow::selectedId() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void MainWindow::select(const QString &id)
{
    for (int row = 0; row < m_list->count(); ++row) {
        if (m_list->item(row)->data(Qt::UserRole).toString() == id)
            m_list->setCurrentRow(row);
    }
}

void MainWindow::refreshSelection()
{
    const std::optional<Profile> profile = m_store->profile(selectedId());
    const bool curvesSupported = m_driver->caps().curves;
    const bool custom = profile && profile->isCustom();

    m_new->setEnabled(curvesSupported);
    m_duplicate->setEnabled(custom && curvesSupported);
    m_rename->setEnabled(custom);
    m_delete->setEnabled(custom);

    m_editor->setVisible(custom && curvesSupported);
    // Until connected, what the driver supports isn't known. The banner covers an old one.
    m_curveNote->setVisible(m_driver->isConnected() && !m_driver->isOutdated() && !curvesSupported);
    m_curveNote->setText(tr("Custom fan curves are not available yet: the installed driver "
                            "does not support them. The built-in modes still work."));

    if (custom) {
        m_radiator->setCurve(profile->curves->radiator);
        m_waterblock->setCurve(profile->curves->waterblock);
        m_pump->setCurve(profile->curves->pump);
        m_detail->setText(tr("Drag the points to shape each curve. Changes are saved "
                             "automatically; press Apply to send them to the cooler."));
    }
    else if (profile) {
        m_detail->setText(modeDescription(profile->mode));
    }

    if (profile) {
        const QString reason = m_controller->cannotApplyReason(*profile);
        m_apply->setEnabled(reason.isEmpty());
        m_apply->setToolTip(reason);
    }
    else {
        m_apply->setEnabled(false);
    }
}

void MainWindow::showNotice(const QString &text)
{
    m_notice->setText(text);
    m_notice->setVisible(!text.isEmpty());
}

void MainWindow::applySelected()
{
    m_controller->apply(selectedId());
}

void MainWindow::saveEditedCurves()
{
    const FanCurves curves { m_radiator->curve(), m_waterblock->curve(), m_pump->curve() };
    const QString reason = validateCurves(curves);
    if (!reason.isEmpty()) {
        showNotice(reason);
        return;
    }
    showNotice({ });
    m_store->updateCurves(selectedId(), curves);
}

void MainWindow::createProfile()
{
    const QString name = QInputDialog::getText(this, tr("New profile"), tr("Name:"));
    if (name.trimmed().isEmpty())
        return;
    select(m_store->create(name, defaultFanCurves()));
}

void MainWindow::duplicateProfile()
{
    const std::optional<Profile> profile = m_store->profile(selectedId());
    if (!profile)
        return;
    const QString name = QInputDialog::getText(this, tr("Duplicate profile"), tr("Name:"),
        QLineEdit::Normal, tr("%1 copy").arg(profile->name));
    if (name.trimmed().isEmpty())
        return;
    select(m_store->duplicate(profile->id, name));
}

void MainWindow::renameProfile()
{
    const std::optional<Profile> profile = m_store->profile(selectedId());
    if (!profile)
        return;
    const QString name = QInputDialog::getText(
        this, tr("Rename profile"), tr("Name:"), QLineEdit::Normal, profile->name);
    if (!name.trimmed().isEmpty())
        m_store->rename(profile->id, name);
}

void MainWindow::deleteProfile()
{
    const std::optional<Profile> profile = m_store->profile(selectedId());
    if (!profile)
        return;
    const auto answer = QMessageBox::question(
        this, tr("Delete profile"), tr("Delete “%1”? This cannot be undone.").arg(profile->name));
    if (answer == QMessageBox::Yes)
        m_store->remove(profile->id);
}

} // namespace coreliquid

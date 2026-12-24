#include "ui/MainWindow.h"

#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/ActiveNote.h"
#include "ui/ProblemArea.h"
#include "ui/ProfileActions.h"
#include "ui/ProfileList.h"
#include "ui/ProfilePage.h"
#include "ui/SettingsBar.h"
#include "ui/StatusStrip.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>

namespace coreliquid {

namespace {

    // systemd returns before the daemon has opened its socket
    constexpr int kPollAfterServiceActionMs = 700;

} // namespace

MainWindow::MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
    ProfileController *controller, ProblemMonitor *problems, QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("CoreLiquid"));

    // Created from top to bottom, which is also the order Tab goes through them
    auto *central = new QWidget(this);
    auto *problemArea = new ProblemArea(driver, service, problems, central);
    auto *status = new StatusStrip(driver, store, controller, central);
    auto *activeNote = new ActiveNote(driver, store, controller, central);
    m_notice = new QLabel(central);
    m_notice->setWordWrap(true);
    m_notice->setStyleSheet(QStringLiteral("color: rgb(220, 60, 60);"));
    m_notice->hide();
    auto *list = new ProfileList(driver, store, controller, central);
    auto *page = new ProfilePage(driver, store, controller, central);
    m_settings = new SettingsBar(central);

    auto *body = new QHBoxLayout;
    body->addWidget(list);
    body->addWidget(page, 1);
    auto *root = new QVBoxLayout(central);
    root->addWidget(problemArea);
    root->addWidget(status);
    root->addWidget(activeNote);
    root->addWidget(m_notice);
    root->addLayout(body, 1);
    root->addWidget(m_settings);
    setCentralWidget(central);
    resize(860, 520);

    auto *actions = new ProfileActions(store, this);
    connect(actions, &ProfileActions::created, list, &ProfileList::select);
    connect(list, &ProfileList::newRequested, actions, &ProfileActions::create);
    connect(list, &ProfileList::duplicateRequested, actions, &ProfileActions::duplicate);
    connect(list, &ProfileList::renameRequested, actions, &ProfileActions::rename);
    connect(list, &ProfileList::deleteRequested, actions, &ProfileActions::remove);
    connect(list, &ProfileList::applyRequested, controller, &ProfileController::apply);
    connect(list, &ProfileList::selectionChanged, page, &ProfilePage::setProfile);
    connect(list, &ProfileList::selectionChanged, this, [this] { showNotice({ }); });
    page->setProfile(list->selectedId());

    connect(page, &ProfilePage::curvesEdited, this, &MainWindow::showNotice);
    connect(activeNote, &ActiveNote::addRequested, this, [this, controller] {
        showNotice({ });
        controller->addActive();
    });
    connect(controller, &ProfileController::activeAdded, list, &ProfileList::select);
    connect(m_settings, &SettingsBar::autostartFailed, this, [this](const QString &path) {
        showNotice(tr("The login entry could not be changed: %1").arg(path));
    });
    followOutcomes(driver, service, controller);
}

void MainWindow::followOutcomes(
    DriverState *driver, ServiceControl *service, ProfileController *controller)
{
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
    connect(controller, &ProfileController::addFailed, this, [this](const QString &reason) {
        showNotice(tr("Could not add the active profile: %1").arg(reason));
    });
    // The tray can apply a profile too, and what is shown is about the last attempt
    connect(controller, &ProfileController::stateChanged, this, [this, controller] {
        if (controller->isApplying())
            showNotice({ });
    });

    connect(service, &ServiceControl::actionStarted, this, [this] { showNotice({ }); });
    connect(service, &ServiceControl::actionFinished, this, [this, driver](const QString &error) {
        if (error.isEmpty())
            QTimer::singleShot(kPollAfterServiceActionMs, driver, &DriverState::pollNow);
        else
            showNotice(tr("The service could not be changed: %1").arg(error));
    });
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
    if (m_settings->keepsRunningInTray() && QSystemTrayIcon::isSystemTrayAvailable()
        && !qApp->isSavingSession()) {
        hide();
        event->ignore();
        return;
    }
    event->accept();
    QCoreApplication::quit();
}

void MainWindow::showNotice(const QString &text)
{
    m_notice->setText(text);
    m_notice->setVisible(!text.isEmpty());
}

} // namespace coreliquid

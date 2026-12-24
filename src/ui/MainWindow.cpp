#include "ui/MainWindow.h"

#include "core/DriverState.h"
#include "core/Problems.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "core/ServiceControl.h"
#include "ui/ActiveNote.h"
#include "ui/Outcomes.h"
#include "ui/ProblemArea.h"
#include "ui/ProfileActions.h"
#include "ui/ProfileList.h"
#include "ui/ProfilePage.h"
#include "ui/SettingsButton.h"
#include "ui/StatusStrip.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace coreliquid {

namespace {

    // systemd returns before the daemon has opened its socket
    constexpr int kPollAfterServiceActionMs = 700;

    /// Keeps the window wide enough for its content, and scrolls when it is too low for it,
    /// as with several problems at once or a large font. Nothing is ever cut off.
    class ContentArea : public QScrollArea {
    public:
        ContentArea(QWidget *content, QWidget *parent)
            : QScrollArea(parent)
        {
            setFrameShape(QFrame::NoFrame);
            setFocusPolicy(Qt::NoFocus);
            setWidgetResizable(true);
            setWidget(content);
        }

        QSize minimumSizeHint() const override
        {
            constexpr int kEnoughHeight = 500;
            return { widget()->minimumSizeHint().width() + verticalScrollBar()->sizeHint().width(),
                kEnoughHeight };
        }

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            if (watched == widget() && event->type() == QEvent::LayoutRequest)
                updateGeometry();
            return QScrollArea::eventFilter(watched, event);
        }
    };

} // namespace

MainWindow::MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
    ProfileDrafts *drafts, ProfileController *controller, ProblemMonitor *problems, QWidget *parent)
    : QMainWindow(parent)
    , m_driver(driver)
    , m_controller(controller)
{
    setWindowTitle(tr("CoreLiquid"));

    // Created from top to bottom, which is also the order Tab goes through them
    auto *content = new QWidget;
    m_problems = new ProblemArea(driver, service, problems, content);
    m_settings = new SettingsButton(driver, content);
    auto *status = new StatusStrip(driver, store, controller, m_settings, content);
    auto *activeNote = new ActiveNote(driver, store, controller, content);
    auto *list = new ProfileList(driver, store, drafts, controller, content);
    m_page = new ProfilePage(driver, store, drafts, controller, content);

    auto *body = new QHBoxLayout;
    body->setSpacing(12);
    body->addWidget(list);
    body->addWidget(m_page, 1);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(12);
    layout->addWidget(m_problems);
    layout->addWidget(status);
    layout->addWidget(activeNote);
    layout->addLayout(body, 1);
    setCentralWidget(new ContentArea(content, this));
    resize(960, 680);
    list->setFocus();

    auto *actions = new ProfileActions(store, drafts, controller, this);
    connect(actions, &ProfileActions::created, list, &ProfileList::select);
    connect(list, &ProfileList::newRequested, actions, &ProfileActions::create);
    connect(m_page, &ProfilePage::duplicateRequested, actions, &ProfileActions::duplicate);
    connect(m_page, &ProfilePage::renameRequested, actions, &ProfileActions::rename);
    connect(m_page, &ProfilePage::deleteRequested, actions, &ProfileActions::remove);
    // The first click has already brought the profile up, so this applies what is shown
    connect(list, &ProfileList::applyRequested, controller, &ProfileController::saveAndApply);
    connect(list, &ProfileList::selectionChanged, m_page, &ProfilePage::setProfile);
    connect(list, &ProfileList::selectionChanged, this, &MainWindow::moveOn);
    m_page->setProfile(list->selectedId());

    connect(actions, &ProfileActions::notDeleted, this, [this](const QString &name) {
        m_problems->showNotice(
            tr("%1 is active now, so it was not deleted. Apply another profile first.")
                .arg(quotedName(name)));
    });
    connect(activeNote, &ActiveNote::addRequested, this, [this, controller] {
        moveOn();
        controller->addActive();
    });
    connect(controller, &ProfileController::activeAdded, list, &ProfileList::select);
    connect(m_settings, &SettingsButton::autostartFailed, this, [this](const QString &path) {
        m_problems->showNotice(tr("The login entry could not be changed: %1").arg(path));
    });
    followOutcomes(driver, service, store, drafts, controller);
    updateWatched();
}

void MainWindow::followOutcomes(DriverState *driver, ServiceControl *service, ProfileStore *store,
    ProfileDrafts *drafts, ProfileController *controller)
{
    // Notices about what the user tried last give way to whatever they do next. The controller
    // decides about those on applying a profile, as some of them stay true meanwhile.
    connect(drafts, &ProfileDrafts::changed, this, &MainWindow::moveOn);
    connect(store, &ProfileStore::changed, this, &MainWindow::moveOn);
    connect(store, &ProfileStore::writeFailed, this, [this](const QString &file) {
        m_problems->showNotice(tr("Your profiles could not be saved, so nothing was changed. Check "
                                  "that the disk is not full and that this file can be written: %1")
                .arg(file));
    });
    const auto showProfileProblems = [this] {
        const QString unsaved = m_controller->unsavedByDriver();
        const auto failure = m_controller->failure();
        m_problems->showProfileProblems(
            unsaved.isEmpty() ? QString() : notSavedByDriverText(unsaved),
            failure ? applyFailedText(failure->profileName, failure->reason, failure->justSaved)
                    : QString());
    };
    connect(controller, &ProfileController::stateChanged, this, showProfileProblems);
    showProfileProblems();
    connect(controller, &ProfileController::addFailed, this, [this](const QString &reason) {
        m_problems->showNotice(tr("Could not add the active profile: %1").arg(reason));
    });
    // The tray can apply a profile too, and only the last attempt at anything is shown
    connect(
        controller, &ProfileController::applyFailed, this, [this] { m_problems->showNotice({ }); });
    connect(controller, &ProfileController::stateChanged, this, [this] {
        if (m_controller->isApplying())
            m_problems->showNotice({ });
    });

    connect(service, &ServiceControl::actionStarted, this, &MainWindow::moveOn);
    connect(service, &ServiceControl::actionFinished, this, [this, driver](const QString &error) {
        if (error.isEmpty())
            QTimer::singleShot(kPollAfterServiceActionMs, driver, &DriverState::pollNow);
        else
            m_problems->showNotice(tr("The service could not be changed: %1").arg(error));
    });
}

void MainWindow::moveOn()
{
    m_problems->showNotice({ });
    m_controller->dismissFailure();
}

void MainWindow::showAndRaise()
{
    show();
    raise();
    activateWindow();
}

void MainWindow::finishEdit()
{
    m_page->finishEdit();
}

bool MainWindow::event(QEvent *event)
{
    const bool handled = QMainWindow::event(event);
    if (event->type() == QEvent::Show)
        windowHandle()->installEventFilter(this);
    if (event->type() == QEvent::Show || event->type() == QEvent::Hide
        || event->type() == QEvent::WindowStateChange)
        updateWatched();
    return handled;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == windowHandle() && event->type() == QEvent::Expose)
        updateWatched();
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::updateWatched()
{
    // On Wayland nobody tells an app that it is minimised, only that it can't be seen
    m_driver->setWatched(
        isVisible() && !isMinimized() && windowHandle() && windowHandle()->isExposed());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Refusing to close during logout would make the session cancel it. Otherwise the window
    // stays, as the user may still decide not to quit.
    event->setAccepted(qApp->isSavingSession());
    if (m_settings->keepsRunningInTray() && QSystemTrayIcon::isSystemTrayAvailable()
        && !qApp->isSavingSession()) {
        hide();
        return;
    }
    emit quitRequested();
}

} // namespace coreliquid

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
    ProfileController *controller, ProblemMonitor *problems, QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("CoreLiquid"));

    // Created from top to bottom, which is also the order Tab goes through them
    auto *content = new QWidget;
    m_problems = new ProblemArea(driver, service, problems, content);
    m_settings = new SettingsButton(driver, content);
    auto *status = new StatusStrip(driver, store, controller, m_settings, content);
    auto *activeNote = new ActiveNote(driver, store, controller, content);
    auto *list = new ProfileList(driver, store, controller, content);
    auto *page = new ProfilePage(driver, store, controller, content);

    auto *body = new QHBoxLayout;
    body->setSpacing(12);
    body->addWidget(list);
    body->addWidget(page, 1);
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

    auto *actions = new ProfileActions(store, this);
    connect(actions, &ProfileActions::created, list, &ProfileList::select);
    connect(list, &ProfileList::newRequested, actions, &ProfileActions::create);
    connect(page, &ProfilePage::duplicateRequested, actions, &ProfileActions::duplicate);
    connect(page, &ProfilePage::renameRequested, actions, &ProfileActions::rename);
    connect(page, &ProfilePage::deleteRequested, actions, &ProfileActions::remove);
    connect(list, &ProfileList::applyRequested, controller, &ProfileController::apply);
    connect(list, &ProfileList::selectionChanged, page, &ProfilePage::setProfile);
    connect(list, &ProfileList::selectionChanged, this, [this] { m_problems->showNotice({ }); });
    page->setProfile(list->selectedId());

    connect(page, &ProfilePage::curvesEdited, this, [this] { m_problems->showNotice({ }); });
    connect(activeNote, &ActiveNote::addRequested, this, [this, controller] {
        m_problems->showNotice({ });
        controller->addActive();
    });
    connect(controller, &ProfileController::activeAdded, list, &ProfileList::select);
    connect(m_settings, &SettingsButton::autostartFailed, this, [this](const QString &path) {
        m_problems->showNotice(tr("The login entry could not be changed: %1").arg(path));
    });
    followOutcomes(driver, service, controller);
}

void MainWindow::followOutcomes(
    DriverState *driver, ServiceControl *service, ProfileController *controller)
{
    connect(controller, &ProfileController::applyFailed, this,
        [this](const QString &name, const QString &reason) {
            m_problems->showNotice(tr("Could not apply %1: %2").arg(quotedName(name), reason));
        });
    connect(controller, &ProfileController::notSavedByDriver, this, [this](const QString &name) {
        m_problems->showNotice(
            tr("%1 is active, but the driver could not save it. It will be lost when the "
               "driver or the computer restarts. Check that the disk is not full, then "
               "apply it again.")
                .arg(quotedName(name)));
    });
    connect(controller, &ProfileController::addFailed, this, [this](const QString &reason) {
        m_problems->showNotice(tr("Could not add the active profile: %1").arg(reason));
    });
    // The tray can apply a profile too, and what is shown is about the last attempt
    connect(controller, &ProfileController::stateChanged, this, [this, controller] {
        if (controller->isApplying())
            m_problems->showNotice({ });
    });

    connect(service, &ServiceControl::actionStarted, this, [this] { m_problems->showNotice({ }); });
    connect(service, &ServiceControl::actionFinished, this, [this, driver](const QString &error) {
        if (error.isEmpty())
            QTimer::singleShot(kPollAfterServiceActionMs, driver, &DriverState::pollNow);
        else
            m_problems->showNotice(tr("The service could not be changed: %1").arg(error));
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

} // namespace coreliquid

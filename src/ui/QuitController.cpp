#include "ui/QuitController.h"

#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "ui/MainWindow.h"
#include "ui/Outcomes.h"

#include <QApplication>
#include <QEvent>
#include <QMessageBox>
#include <QPushButton>

#include <chrono>
#include <utility>

namespace coreliquid {

namespace {

    using namespace std::chrono_literals;

    // An answer takes 2 seconds at most, but a few polls can be ahead of it
    constexpr auto kLongestWait = 5s;

    constexpr int kNamesShown = 5;

} // namespace

QuitController::QuitController(ProfileDrafts *drafts, ProfileController *controller,
    MainWindow *window, std::function<bool()> sessionIsEnding, QObject *parent)
    : QObject(parent)
    , m_drafts(drafts)
    , m_controller(controller)
    , m_window(window)
    , m_sessionIsEnding(std::move(sessionIsEnding))
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_problem = tr("The driver has not answered, so it is not known whether the change is "
                       "running.");
        finishWaiting();
    });
    connect(controller, &ProfileController::stateChanged, this, [this] {
        if (m_timeout.isActive() && !m_controller->isApplying())
            finishWaiting();
    });
    connect(controller, &ProfileController::applyFailed, this,
        [this](const QString &name, const QString &reason, bool justSaved) {
            m_problem = applyFailedText(name, reason, justSaved);
        });
    connect(controller, &ProfileController::notSavedByDriver, this,
        [this](const QString &name) { m_problem = notSavedByDriverText(name); });
    connect(window, &MainWindow::quitRequested, this, &QuitController::request);
    qApp->installEventFilter(this);
}

QuitController::~QuitController()
{
    delete m_question;
}

bool QuitController::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != qApp || event->type() != QEvent::Quit)
        return QObject::eventFilter(watched, event);
    // Qt would close the window first, and give up if that only hides it
    delete m_question;
    event->accept();
    emit confirmed();
    return true;
}

void QuitController::request()
{
    if (m_question) {
        m_question->raise();
        m_question->activateWindow();
        return;
    }
    if (m_timeout.isActive())
        return;

    m_window->finishEdit();
    m_problem.clear();
    if (m_drafts->ids().isEmpty())
        leave();
    else if (qApp->isSavingSession() || m_sessionIsEnding())
        emit confirmed();
    else
        askAboutDrafts();
}

void QuitController::askAboutDrafts()
{
    const QStringList ids = m_drafts->ids();
    QStringList names;
    bool withActive = false;
    for (const QString &id : ids) {
        names << quotedName(m_controller->nameOf(id));
        withActive = withActive || id == m_controller->activeId();
    }
    QString text;
    if (names.size() == 1) {
        text = tr("%1 has unsaved changes.").arg(names.first());
    }
    else {
        const qsizetype more = names.size() - kNamesShown;
        text = tr("These profiles have unsaved changes: %1")
                   .arg(names.first(std::min<qsizetype>(names.size(), kNamesShown))
                           .join(QStringLiteral(", ")));
        if (more > 0)
            text += tr(" and %1 more").arg(more);
    }
    if (withActive)
        text += QStringLiteral("\n\n")
            + tr("%1 is active, so saving also changes the cooling.")
                  .arg(quotedName(m_controller->activeName()));

    m_question = createQuestion();
    m_question->setText(text);
    QPushButton *save = m_question->addButton(tr("Save"), QMessageBox::AcceptRole);
    QPushButton *discard = m_question->addButton(tr("Discard"), QMessageBox::DestructiveRole);
    m_question->addButton(QMessageBox::Cancel);
    m_question->setDefaultButton(save);
    connect(m_question, &QDialog::finished, this, [this, save, discard] {
        const QAbstractButton *chosen = m_question->clickedButton();
        m_question.clear(); // It deletes itself
        if (chosen == save)
            saveAndLeave();
        else if (chosen == discard)
            emit confirmed();
    });
    m_question->show();
}

void QuitController::saveAndLeave()
{
    m_problem.clear();
    if (m_controller->saveAll())
        leave();
    else
        m_window->showAndRaise(); // It says why
}

void QuitController::leave()
{
    m_timeout.start(kLongestWait);
    if (!m_controller->isApplying())
        finishWaiting();
}

void QuitController::finishWaiting()
{
    m_timeout.stop();
    if (!m_problem.isEmpty())
        askDespite(std::exchange(m_problem, { }));
    else if (!m_drafts->ids().isEmpty())
        request(); // The user went on editing meanwhile
    else
        emit confirmed();
}

void QuitController::askDespite(const QString &problem)
{
    m_question = createQuestion();
    m_question->setText(problem);
    QPushButton *quit = m_question->addButton(tr("Quit"), QMessageBox::AcceptRole);
    m_question->addButton(QMessageBox::Cancel);
    m_question->setDefaultButton(quit);
    connect(m_question, &QDialog::finished, this, [this, quit] {
        const bool quits = m_question->clickedButton() == quit;
        m_question.clear();
        if (quits)
            emit confirmed();
    });
    m_question->show();
}

QMessageBox *QuitController::createQuestion()
{
    // It wouldn't be seen above a window that is hidden or minimised
    const bool visible = m_window->isVisible() && !m_window->isMinimized();
    auto *question = new QMessageBox(visible ? m_window : nullptr);
    question->setAttribute(Qt::WA_DeleteOnClose);
    question->setWindowModality(Qt::ApplicationModal);
    question->setWindowTitle(tr("Quit CoreLiquid"));
    question->setTextFormat(Qt::PlainText);
    return question;
}

} // namespace coreliquid

#pragma once

// The one way out of the app. It asks about unsaved changes, and lets a change that is on
// its way to the driver arrive.

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class QMessageBox;

namespace coreliquid {

class MainWindow;
class ProfileController;
class ProfileDrafts;

class QuitController : public QObject {
    Q_OBJECT

public:
    /// While the session ends, drafts are dropped without a question: nobody may be there to
    /// answer, and saving would change profiles, or even the cooling, unasked.
    QuitController(ProfileDrafts *drafts, ProfileController *controller, MainWindow *window,
        std::function<bool()> sessionIsEnding, QObject *parent = nullptr);
    ~QuitController() override;

    /// The user wants to quit. Harmless while it is already being dealt with.
    void request();

signals:
    /// Nothing is in the way any more.
    void confirmed();

protected:
    /// Qt tells the application to quit when the session ends.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void askAboutDrafts();
    void saveAndLeave();
    void leave();
    void finishWaiting();
    void askDespite(const QString &problem);
    QMessageBox *createQuestion();

    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    MainWindow *m_window;
    std::function<bool()> m_sessionIsEnding;
    QPointer<QMessageBox> m_question;
    QTimer m_timeout; ///< Runs while waiting for the driver
    QString m_problem; ///< What the driver said since the user wanted to quit
};

} // namespace coreliquid

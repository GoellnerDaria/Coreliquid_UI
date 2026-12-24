#pragma once

// The window. It only puts the parts together and says what came of the user's
// actions; each part follows the driver and the profiles by itself.

#include <QMainWindow>

namespace coreliquid {

class DriverState;
class ProblemArea;
class ProblemMonitor;
class ProfileController;
class ProfileDrafts;
class ProfilePage;
class ProfileStore;
class ServiceControl;
class SettingsButton;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
        ProfileDrafts *drafts, ProfileController *controller, ProblemMonitor *problems,
        QWidget *parent = nullptr);

    void showAndRaise();

    /// Makes a value that is still being typed part of the draft.
    void finishEdit();

signals:
    /// The user has closed the window, and that should end the app.
    void quitRequested();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateWatched();
    /// The user does something else, so what came of the last thing is old news.
    void moveOn();
    void followOutcomes(DriverState *driver, ServiceControl *service, ProfileStore *store,
        ProfileDrafts *drafts, ProfileController *controller);

    DriverState *m_driver;
    ProfileController *m_controller;
    ProblemArea *m_problems;
    SettingsButton *m_settings;
    ProfilePage *m_page;
};

} // namespace coreliquid

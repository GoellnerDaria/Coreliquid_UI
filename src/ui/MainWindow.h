#pragma once

// The window. It only puts the parts together and says what came of the user's
// actions; each part follows the driver and the profiles by itself.

#include <QMainWindow>

namespace coreliquid {

class DriverState;
class ProblemArea;
class ProblemMonitor;
class ProfileController;
class ProfileStore;
class ServiceControl;
class SettingsButton;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
        ProfileController *controller, ProblemMonitor *problems, QWidget *parent = nullptr);

    void showAndRaise();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void followOutcomes(
        DriverState *driver, ServiceControl *service, ProfileController *controller);

    ProblemArea *m_problems;
    SettingsButton *m_settings;
};

} // namespace coreliquid

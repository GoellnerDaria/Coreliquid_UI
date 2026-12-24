#pragma once

// The window: live readings, the profile list, the curve editor, and the
// banner explaining anything wrong with the driver.

#include <QMainWindow>

class QCheckBox;
class QLabel;
class QListWidget;
class QPushButton;

namespace coreliquid {

class CurveChart;
class DriverState;
class ErrorBanner;
class ProfileController;
class ProfileStore;
class ServiceControl;
struct Profile;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(DriverState *driver, ServiceControl *service, ProfileStore *store,
        ProfileController *controller, QWidget *parent = nullptr);

    void showAndRaise();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    void refreshAll();
    void refreshReadings();
    void refreshActive();
    void refreshList();
    void refreshSelection();
    void showNotice(const QString &text);

    QString selectedId() const;
    void select(const QString &id);
    void createProfile();
    void duplicateProfile();
    void renameProfile();
    void deleteProfile();
    void applySelected();
    void saveEditedCurves();

    DriverState *m_driver;
    ServiceControl *m_service;
    ProfileStore *m_store;
    ProfileController *m_controller;

    ErrorBanner *m_banner = nullptr;
    QLabel *m_temperature = nullptr;
    QLabel *m_active = nullptr;
    QLabel *m_speeds = nullptr;
    QLabel *m_activeNote = nullptr;
    QPushButton *m_addActive = nullptr;
    QPushButton *m_applySaved = nullptr;
    QLabel *m_notice = nullptr;
    QListWidget *m_list = nullptr;
    QPushButton *m_new = nullptr;
    QPushButton *m_duplicate = nullptr;
    QPushButton *m_rename = nullptr;
    QPushButton *m_delete = nullptr;
    QPushButton *m_apply = nullptr;
    QLabel *m_detail = nullptr;
    QLabel *m_curveNote = nullptr;
    QWidget *m_editor = nullptr;
    CurveChart *m_radiator = nullptr;
    CurveChart *m_waterblock = nullptr;
    CurveChart *m_pump = nullptr;
    QCheckBox *m_closeToTray = nullptr;
    QCheckBox *m_autostart = nullptr;
    bool m_refreshingList = false;
    bool m_selectActive = true; ///< Until the daemon has first said what is active
};

} // namespace coreliquid

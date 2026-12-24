#pragma once

// The selected profile: what it does, its curves, and applying it.

#include <QWidget>

class QLabel;
class QPushButton;

namespace coreliquid {

class CurveChart;
class DriverState;
class ProfileController;
class ProfileStore;

class ProfilePage : public QWidget {
    Q_OBJECT

public:
    ProfilePage(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *parent = nullptr);

    void setProfile(const QString &id);

signals:
    /// The user has changed a curve. The reason is empty if it was saved.
    void curvesEdited(const QString &reason);

private:
    void refresh();
    void refreshApply();
    void saveEditedCurves();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QString m_id;
    QLabel *m_detail;
    QWidget *m_editor;
    CurveChart *m_radiator;
    CurveChart *m_waterblock;
    CurveChart *m_pump;
    QLabel *m_curveNote;
    QPushButton *m_apply;
};

} // namespace coreliquid

#pragma once

// The selected profile: what it does, its curves, and applying it.

#include <QFrame>

class QLabel;
class QPushButton;
class QToolButton;

namespace coreliquid {

class CurveChart;
class DriverState;
class ElidedLabel;
class ProfileController;
class ProfileStore;

class ProfilePage : public QFrame {
    Q_OBJECT

public:
    ProfilePage(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *parent = nullptr);

    void setProfile(const QString &id);

signals:
    void duplicateRequested(const QString &id);
    void renameRequested(const QString &id);
    void deleteRequested(const QString &id);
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
    ElidedLabel *m_title;
    QPushButton *m_duplicate;
    QToolButton *m_more;
    QLabel *m_detail;
    QWidget *m_editor;
    CurveChart *m_radiator;
    CurveChart *m_waterblock;
    CurveChart *m_pump;
    QLabel *m_curveNote;
    QPushButton *m_apply;
    bool m_focusApplyAgain = false; ///< It had the focus when it was disabled
};

} // namespace coreliquid

#pragma once

// The selected profile: what it does, its curves, and applying it.

#include <QFrame>

class QLabel;
class QPushButton;
class QToolButton;

namespace coreliquid {

class CurveEditor;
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
    /// The user has changed a curve, and it was saved.
    void curvesEdited();

private:
    void refresh();
    void refreshTemperature();
    void refreshApply();
    QString readOnlyReason() const;

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QString m_id;
    ElidedLabel *m_title;
    QPushButton *m_duplicate;
    QToolButton *m_more;
    QLabel *m_detail;
    CurveEditor *m_editor;
    QLabel *m_curveNote; ///< On built-in profiles, why there are no others
    QPushButton *m_apply;
    bool m_focusApplyAgain = false; ///< It had the focus when it was disabled
};

} // namespace coreliquid

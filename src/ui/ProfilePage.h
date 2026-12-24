#pragma once

// The selected profile: what it does, its curves with any unsaved changes, and what can be
// done with them.

#include <QFrame>

class QAction;
class QLabel;
class QPushButton;
class QToolButton;

namespace coreliquid {

class CurveEditor;
class DriverState;
class ElidedLabel;
class ProfileController;
class ProfileDrafts;
class ProfileStore;
struct Profile;

class ProfilePage : public QFrame {
    Q_OBJECT

public:
    ProfilePage(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
        ProfileController *controller, QWidget *parent = nullptr);

    /// A value that is still being typed counts for the profile shown until now.
    void setProfile(const QString &id);

    /// Makes a value that is still being typed part of the draft.
    void finishEdit();

signals:
    void duplicateRequested(const QString &id);
    void renameRequested(const QString &id);
    void deleteRequested(const QString &id);

private:
    void refresh();
    void refreshTemperature();
    void refreshActions();
    QString readOnlyReason() const;
    QString curveNote(const Profile &builtin) const;

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    QString m_id;
    ElidedLabel *m_title;
    QPushButton *m_duplicate;
    QToolButton *m_more;
    QAction *m_delete;
    QLabel *m_detail;
    CurveEditor *m_editor;
    QLabel *m_curveNote; ///< On built-in profiles, why there are no others or no copy
    QPushButton *m_discard;
    QPushButton *m_save;
    QPushButton *m_apply;
    bool m_focusApplyAgain = false; ///< It had the focus when it was disabled
};

} // namespace coreliquid

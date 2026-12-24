#pragma once

// The profiles to choose from, in two groups, with the active one and unsaved
// changes marked.

#include <QFrame>

class QListWidget;
class QPushButton;

namespace coreliquid {

class DriverState;
class ProfileController;
class ProfileDrafts;
class ProfileStore;

class ProfileList : public QFrame {
    Q_OBJECT

public:
    ProfileList(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
        ProfileController *controller, QWidget *parent = nullptr);

    QString selectedId() const;
    void select(const QString &id);

signals:
    void selectionChanged(const QString &id);
    /// The user has double-clicked a profile.
    void applyRequested(const QString &id);
    void newRequested();

private:
    void rebuild();
    void refreshMarks();
    void addHeader(const QString &text);
    void refreshNew();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    QListWidget *m_list;
    QPushButton *m_new;
    bool m_rebuilding = false;
    bool m_selectActive = true; ///< Until the daemon has first said what is active
};

} // namespace coreliquid

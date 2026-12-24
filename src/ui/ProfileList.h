#pragma once

// The profiles to choose from, with the active one marked.

#include <QWidget>

class QListWidget;
class QPushButton;

namespace coreliquid {

class DriverState;
class ProfileController;
class ProfileStore;

class ProfileList : public QWidget {
    Q_OBJECT

public:
    ProfileList(DriverState *driver, ProfileStore *store, ProfileController *controller,
        QWidget *parent = nullptr);

    QString selectedId() const;
    void select(const QString &id);

signals:
    void selectionChanged(const QString &id);
    /// The user has double-clicked a profile.
    void applyRequested(const QString &id);
    void newRequested();
    void duplicateRequested(const QString &id);
    void renameRequested(const QString &id);
    void deleteRequested(const QString &id);

private:
    void rebuild();
    void refreshButtons();

    DriverState *m_driver;
    ProfileStore *m_store;
    ProfileController *m_controller;
    QListWidget *m_list;
    QPushButton *m_new;
    QPushButton *m_duplicate;
    QPushButton *m_rename;
    QPushButton *m_delete;
    bool m_rebuilding = false;
    bool m_selectActive = true; ///< Until the daemon has first said what is active
};

} // namespace coreliquid

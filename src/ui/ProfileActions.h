#pragma once

// The dialogs that create, copy, rename and delete profiles.

#include <QObject>
#include <QString>

class QWidget;

namespace coreliquid {

class ProfileController;
class ProfileDrafts;
class ProfileStore;

class ProfileActions : public QObject {
    Q_OBJECT

public:
    /// The dialogs open above the window.
    ProfileActions(
        ProfileStore *store, ProfileDrafts *drafts, ProfileController *controller, QWidget *window);

    void create();
    /// The copy gets the curves as they are shown, with unsaved changes. Those of a built-in
    /// mode are raised to the limits.
    void duplicate(const QString &id);
    void rename(const QString &id);
    void remove(const QString &id);

signals:
    void created(const QString &id);
    /// It is the active one by now.
    void notDeleted(const QString &profileName);

private:
    ProfileStore *m_store;
    ProfileDrafts *m_drafts;
    ProfileController *m_controller;
    QWidget *m_window;
};

} // namespace coreliquid

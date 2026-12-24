#pragma once

// The dialogs that create, copy, rename and delete profiles.

#include <QObject>
#include <QString>

class QWidget;

namespace coreliquid {

class ProfileStore;

class ProfileActions : public QObject {
    Q_OBJECT

public:
    /// The dialogs open above the window.
    ProfileActions(ProfileStore *store, QWidget *window);

    void create();
    void duplicate(const QString &id);
    void rename(const QString &id);
    void remove(const QString &id);

signals:
    void created(const QString &id);

private:
    ProfileStore *m_store;
    QWidget *m_window;
};

} // namespace coreliquid

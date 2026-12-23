#pragma once

// Keeps one copy of the app running: a second launch asks the first to show
// its window, then exits.

#include <QLocalServer>
#include <QObject>

namespace coreliquid {

class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(const QString &name, QObject *parent = nullptr);

    /// True if this is the only instance. False means another one was told to
    /// show itself, and this one should exit.
    bool claim();

signals:
    void showRequested();

private:
    QString m_name;
    QLocalServer m_server;
};

/// Name unique to the current user, so two users' instances don't collide.
QString defaultInstanceName();

} // namespace coreliquid

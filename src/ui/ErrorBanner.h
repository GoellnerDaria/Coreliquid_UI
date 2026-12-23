#pragma once

// What went wrong with the driver and how to fix it, shown inside the window.

#include "core/Diagnostics.h"

#include <QFrame>

class QLabel;
class QLineEdit;
class QPushButton;

namespace coreliquid {

class ErrorBanner : public QFrame {
    Q_OBJECT

public:
    explicit ErrorBanner(QWidget *parent = nullptr);

    void showReport(const HealthReport &report);
    void setBusy(bool busy);

signals:
    void startRequested();
    void restartRequested();

private:
    QLabel *m_title;
    QLabel *m_message;
    QWidget *m_commandRow;
    QLineEdit *m_command;
    QPushButton *m_start;
    QPushButton *m_restart;
};

} // namespace coreliquid

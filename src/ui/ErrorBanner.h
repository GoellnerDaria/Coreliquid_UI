#pragma once

// One thing that is wrong and how to fix it, shown inside the window.

#include "core/Diagnostics.h"
#include "core/Problems.h"

#include <QFrame>
#include <QTimer>
#include <QUrl>

class QLabel;
class QLineEdit;
class QPushButton;

namespace coreliquid {

class GlyphLabel;

class ErrorBanner : public QFrame {
    Q_OBJECT

public:
    explicit ErrorBanner(QWidget *parent = nullptr);

    /// Hides the banner if there is nothing wrong with the driver.
    void showReport(const HealthReport &report);
    void showProblem(Problem problem);
    void showWarning(const QString &text);
    void setBusy(bool busy);

signals:
    void startRequested();
    void restartRequested();

private:
    void setSeverity(Severity severity);
    void setCommand(const QString &command);
    void copyCommand();
    void showCopied(bool copied);

    GlyphLabel *m_icon;
    QLabel *m_title;
    QLabel *m_message;
    QWidget *m_commandRow;
    QLineEdit *m_command;
    QPushButton *m_copy;
    QTimer m_copied; ///< Runs while the button says that it has copied
    QPushButton *m_help;
    QUrl m_helpUrl;
    QPushButton *m_start;
    QPushButton *m_restart;
};

} // namespace coreliquid

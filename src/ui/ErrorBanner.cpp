#include "ui/ErrorBanner.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace coreliquid {

ErrorBanner::ErrorBanner(QWidget *parent)
    : QFrame(parent)
    , m_title(new QLabel(this))
    , m_message(new QLabel(this))
    , m_commandRow(new QWidget(this))
    , m_command(new QLineEdit(m_commandRow))
    , m_start(new QPushButton(tr("Start service"), this))
    , m_restart(new QPushButton(tr("Restart service"), this))
{
    setObjectName(QStringLiteral("errorBanner"));
    // Translucent, so it reads correctly on light and dark themes alike
    setStyleSheet(QStringLiteral("#errorBanner { background: rgba(220, 50, 50, 40);"
                                 " border: 1px solid rgba(220, 50, 50, 160);"
                                 " border-radius: 6px; }"));

    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);
    m_message->setWordWrap(true);

    m_command->setReadOnly(true);
    auto *copy = new QPushButton(tr("Copy"), m_commandRow);
    connect(copy, &QPushButton::clicked, this,
        [this] { QGuiApplication::clipboard()->setText(m_command->text()); });
    auto *commandLayout = new QHBoxLayout(m_commandRow);
    commandLayout->setContentsMargins(0, 0, 0, 0);
    commandLayout->addWidget(m_command);
    commandLayout->addWidget(copy);

    connect(m_start, &QPushButton::clicked, this, &ErrorBanner::startRequested);
    connect(m_restart, &QPushButton::clicked, this, &ErrorBanner::restartRequested);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(m_start);
    buttons->addWidget(m_restart);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_title);
    layout->addWidget(m_message);
    layout->addWidget(m_commandRow);
    layout->addLayout(buttons);
}

void ErrorBanner::showReport(const HealthReport &report)
{
    m_title->setText(report.title);
    m_message->setText(report.message);
    m_message->setVisible(!report.message.isEmpty());
    m_command->setText(report.fixCommand);
    m_commandRow->setVisible(!report.fixCommand.isEmpty());
    m_start->setVisible(report.canStart);
    m_restart->setVisible(report.canRestart);
    setVisible(report.health != Health::Healthy && report.health != Health::Connecting);
}

void ErrorBanner::showProblem(Problem problem)
{
    const ProblemReport report = describeProblem(problem);
    m_title->setText(report.title);
    m_message->setText(report.message);
    m_commandRow->hide();
    m_start->hide();
    m_restart->hide();
    show();
}

void ErrorBanner::setBusy(bool busy)
{
    m_start->setEnabled(!busy);
    m_restart->setEnabled(!busy);
}

} // namespace coreliquid

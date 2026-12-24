#include "ui/ErrorBanner.h"

#include "ui/Glyph.h"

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
    , m_icon(new GlyphLabel(Glyph::Warning, &Colors::critical, this))
    , m_title(new QLabel(this))
    , m_message(new QLabel(this))
    , m_commandRow(new QWidget(this))
    , m_command(new QLineEdit(m_commandRow))
    , m_start(new QPushButton(tr("Start service"), this))
    , m_restart(new QPushButton(tr("Restart service"), this))
{
    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    for (QLabel *label : { m_title, m_message }) {
        label->setWordWrap(true);
        label->setTextFormat(Qt::PlainText);
    }

    m_command->setReadOnly(true);
    m_command->setAccessibleName(tr("Command that fixes this"));
    auto *copy = new QPushButton(tr("Copy"), m_commandRow);
    copy->setAccessibleName(tr("Copy the command"));
    connect(copy, &QPushButton::clicked, this,
        [this] { QGuiApplication::clipboard()->setText(m_command->text()); });
    auto *commandLayout = new QHBoxLayout(m_commandRow);
    commandLayout->setContentsMargins(0, 4, 0, 0);
    commandLayout->addWidget(m_command);
    commandLayout->addWidget(copy);
    // The commands come before the buttons on screen too
    setTabOrder(m_command, copy);
    setTabOrder(copy, m_start);
    setTabOrder(m_start, m_restart);

    connect(m_start, &QPushButton::clicked, this, &ErrorBanner::startRequested);
    connect(m_restart, &QPushButton::clicked, this, &ErrorBanner::restartRequested);

    auto *text = new QVBoxLayout;
    text->setSpacing(4);
    text->addWidget(m_title);
    text->addWidget(m_message);
    text->addWidget(m_commandRow);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(12);
    layout->addWidget(m_icon, 0, Qt::AlignTop);
    layout->addLayout(text, 1);
    layout->addWidget(m_start, 0, Qt::AlignVCenter);
    layout->addWidget(m_restart, 0, Qt::AlignVCenter);

    setSeverity(Severity::Critical);
}

void ErrorBanner::setSeverity(Severity severity)
{
    const bool critical = severity == Severity::Critical;
    m_icon->setGlyph(Glyph::Warning, critical ? &Colors::critical : &Colors::warning);
    setProperty("tone", critical ? QStringLiteral("critical") : QStringLiteral("warning"));
    restyle(this);
}

void ErrorBanner::showReport(const HealthReport &report)
{
    setSeverity(report.severity);
    m_title->setText(report.title);
    m_message->setText(report.message);
    m_message->setVisible(!report.message.isEmpty());
    m_command->setText(report.fixCommand);
    m_command->setCursorPosition(0);
    m_commandRow->setVisible(!report.fixCommand.isEmpty());
    m_start->setVisible(report.canStart);
    m_restart->setVisible(report.canRestart);
    setVisible(report.health != Health::Healthy && report.health != Health::Connecting);
}

void ErrorBanner::showProblem(Problem problem)
{
    const ProblemReport report = describeProblem(problem);
    showWarning(report.title);
    setSeverity(report.severity);
    m_message->setText(report.message);
    m_message->show();
}

void ErrorBanner::showWarning(const QString &text)
{
    setSeverity(Severity::Warning);
    m_title->setText(text);
    m_message->hide();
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

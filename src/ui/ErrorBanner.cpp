#include "ui/ErrorBanner.h"

#include "ui/Glyph.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace coreliquid {

namespace {

    constexpr int kCopiedShownMs = 2000;

} // namespace

ErrorBanner::ErrorBanner(QWidget *parent)
    : QFrame(parent)
    , m_icon(new GlyphLabel(Glyph::Warning, &Colors::critical, this))
    , m_title(new QLabel(this))
    , m_message(new QLabel(this))
    , m_commandRow(new QWidget(this))
    , m_command(new QLineEdit(m_commandRow))
    , m_copy(new QPushButton(m_commandRow))
    , m_help(new QPushButton(tr("Installation instructions"), this))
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
    // As wide as it gets, so that the command beside it stays in place
    showCopied(true);
    m_copy->ensurePolished();
    m_copy->setMinimumWidth(m_copy->sizeHint().width());
    showCopied(false);
    connect(m_copy, &QPushButton::clicked, this, &ErrorBanner::copyCommand);
    m_copied.setSingleShot(true);
    m_copied.setInterval(kCopiedShownMs);
    connect(&m_copied, &QTimer::timeout, this, [this] { showCopied(false); });
    auto *commandLayout = new QHBoxLayout(m_commandRow);
    commandLayout->setContentsMargins(0, 4, 0, 0);
    commandLayout->addWidget(m_command);
    commandLayout->addWidget(m_copy);
    // The commands come before the buttons on screen too
    setTabOrder(m_command, m_copy);
    setTabOrder(m_copy, m_help);
    setTabOrder(m_help, m_start);
    setTabOrder(m_start, m_restart);

    connect(m_help, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(m_helpUrl); });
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
    layout->addWidget(m_help, 0, Qt::AlignVCenter);
    layout->addWidget(m_start, 0, Qt::AlignVCenter);
    layout->addWidget(m_restart, 0, Qt::AlignVCenter);

    setSeverity(Severity::Critical);
}

void ErrorBanner::setSeverity(Severity severity)
{
    switch (severity) {
    case Severity::Warning:
        m_icon->setGlyph(Glyph::Warning, &Colors::warning);
        setProperty("tone", QStringLiteral("warning"));
        break;
    case Severity::Critical:
        m_icon->setGlyph(Glyph::Warning, &Colors::critical);
        setProperty("tone", QStringLiteral("critical"));
        break;
    case Severity::Urgent:
        m_icon->setGlyph(Glyph::Warning, &Colors::onUrgent);
        setProperty("tone", QStringLiteral("urgent"));
        break;
    }
    // The colour of the text depends on it too
    for (QWidget *widget : { static_cast<QWidget *>(this), static_cast<QWidget *>(m_title),
             static_cast<QWidget *>(m_message) })
        restyle(widget);
}

void ErrorBanner::setCommand(const QString &command)
{
    // Every failed poll can bring the same report again
    if (m_command->text() != command) {
        m_command->setText(command);
        m_command->setCursorPosition(0);
        m_copied.stop();
        showCopied(false);
    }
    m_commandRow->setVisible(!command.isEmpty());
}

void ErrorBanner::copyCommand()
{
    QGuiApplication::clipboard()->setText(m_command->text());
    showCopied(true);
    m_copied.start();
}

void ErrorBanner::showCopied(bool copied)
{
    m_copy->setText(copied ? tr("Copied") : tr("Copy"));
    m_copy->setIcon(copied ? glyphIcon(Glyph::Check) : QIcon());
    m_copy->setAccessibleName(copied ? tr("Copied") : tr("Copy the command"));
}

void ErrorBanner::showReport(const HealthReport &report)
{
    setSeverity(report.severity);
    m_title->setText(report.title);
    m_message->setText(report.message);
    m_message->setVisible(!report.message.isEmpty());
    setCommand(report.fixCommand);
    m_helpUrl = QUrl(report.helpUrl);
    m_help->setToolTip(report.helpUrl);
    m_help->setVisible(!report.helpUrl.isEmpty());
    m_start->setVisible(report.canStart);
    m_restart->setVisible(report.canRestart);
    setVisible(report.isProblem());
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
    m_help->hide();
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

#include "ui/Theme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QRegularExpression>
#include <QStyle>
#include <QStyleHints>
#include <QWidget>

namespace coreliquid {

namespace {

    const Colors *s_current = nullptr;

    // Every focusable control keeps a transparent border in the width of the focus ring,
    // so that nothing moves when it appears.
    const auto kStyleSheet = QStringLiteral(R"(
QFrame[tone] { border: 1px solid @border; border-radius: 10px; background: @card; }
QFrame[tone="warning"] { border-color: @warning; background: @warningFill; }
QFrame[tone="critical"] { border-color: @critical; background: @criticalFill; }
QFrame[tone="urgent"] { border-color: @critical; background: @urgentFill; }

QLabel { color: @text; background: transparent; }
QFrame[tone="urgent"] QLabel { color: @onUrgent; }
QLabel[caption="true"] { color: @mutedText; }

QPushButton, QToolButton {
    color: @text;
    background: @button;
    border: 2px solid transparent;
    border-radius: 7px;
    padding: 5px 12px;
}
QToolButton { padding: 5px; }
QPushButton:hover, QToolButton:hover, QPushButton:pressed, QToolButton:pressed {
    background: @buttonHover;
}
QPushButton:focus, QToolButton:focus { border-color: @accent; }
QPushButton:disabled, QToolButton:disabled { color: @mutedText; background: @button; }
QToolButton::menu-indicator { image: none; }

QPushButton[primary="true"]:enabled { color: @onAccent; background: @accentFill; }
QPushButton[primary="true"]:enabled:hover { background: @accentFillHover; }
QPushButton[primary="true"]:focus { border-color: @text; }

QRadioButton {
    color: @text;
    background: @button;
    border: 2px solid transparent;
    border-radius: 7px;
    padding: 4px 12px 4px 4px; /* The spacing is there twice, for the hidden indicator too */
    spacing: 8px;
}
QRadioButton::indicator { width: 0; height: 0; image: none; border: none; }
QRadioButton:hover { background: @buttonHover; }
QRadioButton:checked { background: @selection; border-color: @inputBorder; }
QRadioButton:focus { border-color: @accent; }

QLineEdit, QSpinBox {
    color: @text;
    background: @card;
    border: 1px solid @inputBorder;
    border-radius: 6px;
    padding: 5px;
}
QLineEdit:focus, QSpinBox:focus { border: 2px solid @accent; padding: 4px; }
QSpinBox:disabled { color: @mutedText; background: @button; border-color: @button; }
QSpinBox QLineEdit, QSpinBox QLineEdit:focus {
    background: transparent;
    border: none;
    padding: 0;
}

QListView { color: @text; background: transparent; border: none; outline: none; }

QScrollBar { background: transparent; border: none; margin: 0; }
QScrollBar:vertical { width: 12px; }
QScrollBar:horizontal { height: 12px; }
QScrollBar::handle { background: @inputBorder; border-radius: 4px; margin: 2px; }
QScrollBar::handle:vertical { min-height: 32px; }
QScrollBar::handle:horizontal { min-width: 32px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QMenu { color: @text; background: @card; border: 1px solid @inputBorder; padding: 5px; }
QMenu::item { color: @text; padding: 6px 18px 6px 12px; border-radius: 5px; }
QMenu::item:disabled { color: @mutedText; }
QMenu::item:selected:enabled { color: @onAccent; background: @accentFill; }
QMenu::separator { height: 1px; margin: 5px 8px; background: @border; }

QToolTip { color: @text; background: @card; border: 1px solid @inputBorder; padding: 4px; }

QDialogButtonBox { dialogbuttonbox-buttons-have-icons: 0; }
)");

} // namespace

const Colors &lightColors()
{
    static const Colors colors {
        .window = 0xf3f4f6,
        .card = 0xffffff,
        .text = 0x16191d,
        .mutedText = 0x59616c,
        .border = 0xd8dce2,
        .inputBorder = 0x7c8590,
        .button = 0xe9ecf0,
        .buttonHover = 0xdce1e7,
        .selection = 0xe3ecfd,
        .forbidden = 0xe9ecf0,
        .accent = 0x2563eb,
        .accentFill = 0x2563eb,
        .accentFillHover = 0x1d55d0,
        .onAccent = 0xffffff,
        .critical = 0xb42318,
        .criticalFill = 0xfdecea,
        .warning = 0x9a5b00,
        .warningFill = 0xfdf3dc,
        .urgentFill = 0xb42318,
        .onUrgent = 0xffffff,
    };
    return colors;
}

const Colors &darkColors()
{
    static const Colors colors {
        .window = 0x15171b,
        .card = 0x1f2227,
        .text = 0xe8eaed,
        .mutedText = 0xa8b0bb,
        .border = 0x363b43,
        .inputBorder = 0x7f8894,
        .button = 0x2e333b,
        .buttonHover = 0x3a404a,
        .selection = 0x26344f,
        .forbidden = 0x2e333b,
        .accent = 0x8ab4ff,
        .accentFill = 0x2f6bed,
        .accentFillHover = 0x2a62dc,
        .onAccent = 0xffffff,
        .critical = 0xff8a80,
        .criticalFill = 0x3a1f1f,
        .warning = 0xf5b94a,
        .warningFill = 0x382c14,
        .urgentFill = 0xb42318,
        .onUrgent = 0xffffff,
    };
    return colors;
}

const Colors &colors()
{
    return s_current ? *s_current : lightColors();
}

QPalette paletteFor(const Colors &colors)
{
    QPalette palette;
    // Whatever isn't named below is a shade between two controls
    for (int role = 0; role < QPalette::NColorRoles; ++role)
        palette.setColor(static_cast<QPalette::ColorRole>(role), colors.border);

    palette.setColor(QPalette::Window, colors.window);
    palette.setColor(QPalette::Base, colors.card);
    palette.setColor(QPalette::AlternateBase, colors.window);
    palette.setColor(QPalette::Button, colors.button);
    palette.setColor(QPalette::ToolTipBase, colors.card);
    for (QPalette::ColorRole role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
             QPalette::BrightText, QPalette::ToolTipText }) {
        palette.setColor(role, colors.text);
        palette.setColor(QPalette::Disabled, role, colors.mutedText);
    }
    palette.setColor(QPalette::PlaceholderText, colors.mutedText);
    palette.setColor(QPalette::Highlight, colors.accentFill);
    palette.setColor(QPalette::HighlightedText, colors.onAccent);
    palette.setColor(QPalette::Link, colors.accent);
    palette.setColor(QPalette::LinkVisited, colors.accent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent, colors.accentFill);
#endif
    return palette;
}

QString styleSheetFor(const Colors &colors)
{
    const QHash<QString, QColor> values {
        { QStringLiteral("card"), colors.card },
        { QStringLiteral("text"), colors.text },
        { QStringLiteral("mutedText"), colors.mutedText },
        { QStringLiteral("border"), colors.border },
        { QStringLiteral("inputBorder"), colors.inputBorder },
        { QStringLiteral("button"), colors.button },
        { QStringLiteral("buttonHover"), colors.buttonHover },
        { QStringLiteral("selection"), colors.selection },
        { QStringLiteral("accent"), colors.accent },
        { QStringLiteral("accentFill"), colors.accentFill },
        { QStringLiteral("accentFillHover"), colors.accentFillHover },
        { QStringLiteral("onAccent"), colors.onAccent },
        { QStringLiteral("critical"), colors.critical },
        { QStringLiteral("criticalFill"), colors.criticalFill },
        { QStringLiteral("warning"), colors.warning },
        { QStringLiteral("warningFill"), colors.warningFill },
        { QStringLiteral("urgentFill"), colors.urgentFill },
        { QStringLiteral("onUrgent"), colors.onUrgent },
    };
    static const QRegularExpression name(QStringLiteral("@(\\w+)"));
    QString sheet;
    qsizetype done = 0;
    for (QRegularExpressionMatchIterator it = name.globalMatch(kStyleSheet); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        sheet += QStringView(kStyleSheet).mid(done, match.capturedStart() - done);
        // An unknown name stays as it is, which tst_theme notices
        const auto value = values.constFind(match.captured(1));
        sheet += value == values.constEnd() ? match.captured() : value->name();
        done = match.capturedEnd();
    }
    return sheet + QStringView(kStyleSheet).mid(done);
}

QFont scaledFont(QFont font, qreal factor)
{
    if (font.pixelSize() > 0)
        font.setPixelSize(qRound(font.pixelSize() * factor));
    else
        font.setPointSizeF(font.pointSizeF() * factor);
    return font;
}

void restyle(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

Theme::Theme(QObject *parent)
    : QObject(parent)
{
    const QPalette desktop = QGuiApplication::palette();
    m_darkByDefault = desktop.color(QPalette::Window).lightness()
        < desktop.color(QPalette::WindowText).lightness();

    // A desktop style brings its own colours and shapes for some controls, and a dialog
    // drawn by the desktop would ignore all of this
    QApplication::setStyle(QStringLiteral("Fusion"));
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);

    const QStyleHints *hints = QGuiApplication::styleHints();
    connect(hints, &QStyleHints::colorSchemeChanged, this, &Theme::apply);
    apply(hints->colorScheme());
}

void Theme::apply(Qt::ColorScheme scheme)
{
    const bool dark
        = scheme == Qt::ColorScheme::Unknown ? m_darkByDefault : scheme == Qt::ColorScheme::Dark;
    s_current = dark ? &darkColors() : &lightColors();
    QApplication::setPalette(paletteFor(*s_current));
    qApp->setStyleSheet(styleSheetFor(*s_current));
}

} // namespace coreliquid

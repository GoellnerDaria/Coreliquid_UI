#pragma once

// The one place for colours, light and dark, and for how controls look. Styling
// everything here, instead of leaving part of it to the desktop's style, is what keeps
// text and background from ever coming from different themes.

#include <QColor>
#include <QObject>

class QFont;
class QPalette;
class QWidget;

namespace coreliquid {

/// What a colour is for. tst_theme lists which of them meet, and checks the contrast.
struct Colors {
    QColor window; ///< Behind the cards, and in dialogs
    QColor card;
    QColor text;
    QColor mutedText; ///< Captions, explanations and anything disabled
    QColor border; ///< Decoration only, nothing may depend on seeing it
    QColor inputBorder; ///< Shows where a text field is
    QColor button;
    QColor buttonHover;
    QColor selection; ///< Behind the selected row or choice
    QColor forbidden; ///< The part of a chart where no point can be

    QColor accent; ///< Marks, lines and the focus ring
    QColor accentFill; ///< The same accent, as the background of onAccent
    QColor accentFillHover;
    QColor onAccent;

    // Only ever used for problems, next to an icon and text
    QColor critical;
    QColor criticalFill;
    QColor warning;
    QColor warningFill;
    QColor urgentFill; ///< The background of onUrgent, for danger to the hardware
    QColor onUrgent;
};

const Colors &lightColors();
const Colors &darkColors();

/// The set in use, for whatever paints itself.
const Colors &colors();

QPalette paletteFor(const Colors &colors);
QString styleSheetFor(const Colors &colors);

/// The font in another size, whether it is measured in points or pixels.
QFont scaledFont(QFont font, qreal factor);

/// Applies style rules that depend on a property which has just changed.
void restyle(QWidget *widget);

/// Styles the whole application and follows the desktop between light and dark.
class Theme : public QObject {
    Q_OBJECT

public:
    explicit Theme(QObject *parent = nullptr);

private:
    void apply(Qt::ColorScheme scheme);

    bool m_darkByDefault; ///< For desktops that don't say which one they use
};

} // namespace coreliquid

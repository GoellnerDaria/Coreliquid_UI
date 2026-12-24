#pragma once

// The few symbols the window uses, drawn by hand: a font may lack them, or show them as
// colourful emoji. They are painted in the current colours, so they follow a change
// between light and dark without being told.

#include "ui/Theme.h"

#include <QIcon>
#include <QWidget>

class QPainter;

namespace coreliquid {

enum class Glyph { Check, Gear, Info, More, Plus, Warning };

/// Any colour of the current set, such as &Colors::text.
using ColorRole = QColor Colors::*;

void paintGlyph(QPainter &painter, Glyph glyph, const QRectF &rect, const QColor &color);

/// For buttons. Muted while they are disabled.
QIcon glyphIcon(Glyph glyph);

/// A symbol on its own, in the height of the text beside it. It says nothing to a screen
/// reader, so the text has to.
class GlyphLabel : public QWidget {
public:
    GlyphLabel(Glyph glyph, ColorRole role, QWidget *parent = nullptr);

    void setGlyph(Glyph glyph, ColorRole role);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Glyph m_glyph;
    ColorRole m_role;
};

} // namespace coreliquid

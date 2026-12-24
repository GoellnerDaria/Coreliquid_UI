#include "ui/Glyph.h"

#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>

namespace coreliquid {

namespace {

    class GlyphEngine : public QIconEngine {
    public:
        explicit GlyphEngine(Glyph glyph)
            : m_glyph(glyph)
        {
        }

        void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
        {
            paintGlyph(*painter, m_glyph, rect,
                mode == QIcon::Disabled ? colors().mutedText : colors().text);
        }

        QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
        {
            QPixmap pixmap(size);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            paint(&painter, QRect(QPoint(), size), mode, state);
            return pixmap;
        }

        QIconEngine *clone() const override { return new GlyphEngine(*this); }

    private:
        Glyph m_glyph;
    };

    QPainterPath gearPath()
    {
        QPainterPath path;
        constexpr int kTeeth = 8;
        QPainterPath tooth;
        tooth.addRoundedRect(QRectF(-2, -9.5, 4, 5), 1, 1);
        path.addEllipse(QPointF(), 7, 7);
        for (int i = 0; i < kTeeth; ++i)
            path = path.united(QTransform().rotate(360.0 * i / kTeeth).map(tooth));
        QPainterPath hole;
        hole.addEllipse(QPointF(), 3, 3);
        return path.subtracted(hole).translated(10, 10);
    }

    /// An exclamation mark, or upside down the letter i.
    void paintMark(QPainter &painter, qreal top, bool upsideDown)
    {
        painter.save();
        painter.translate(10, top + 4);
        if (upsideDown)
            painter.rotate(180);
        painter.drawLine(QPointF(0, -3.6), QPointF(0, 0.8));
        painter.drawPoint(QPointF(0, 3.8));
        painter.restore();
    }

} // namespace

void paintGlyph(QPainter &painter, Glyph glyph, const QRectF &rect, const QColor &color)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    // Everything below is drawn on a grid of 20 by 20
    const qreal scale = std::min(rect.width(), rect.height()) / 20;
    painter.translate(rect.center() - QPointF(10, 10) * scale);
    painter.scale(scale, scale);

    const QPen pen(color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    switch (glyph) {
    case Glyph::Check:
        painter.drawPolyline(QPolygonF { { 4, 10.5 }, { 8.2, 14.7 }, { 16, 5.8 } });
        break;
    case Glyph::Gear: {
        static const QPainterPath gear = gearPath();
        painter.fillPath(gear, color);
        break;
    }
    case Glyph::Info:
        painter.drawEllipse(QPointF(10, 10), 8, 8);
        paintMark(painter, 6, true);
        break;
    case Glyph::More:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        for (int x : { 4, 10, 16 })
            painter.drawEllipse(QPointF(x, 10), 1.8, 1.8);
        break;
    case Glyph::Plus:
        painter.drawLine(QPointF(10, 4), QPointF(10, 16));
        painter.drawLine(QPointF(4, 10), QPointF(16, 10));
        break;
    case Glyph::Warning:
        painter.drawPolygon(QPolygonF { { 10, 2.5 }, { 18.5, 17.5 }, { 1.5, 17.5 } });
        paintMark(painter, 7.6, false);
        break;
    }
    painter.restore();
}

QIcon glyphIcon(Glyph glyph)
{
    return QIcon(new GlyphEngine(glyph));
}

GlyphLabel::GlyphLabel(Glyph glyph, ColorRole role, QWidget *parent)
    : QWidget(parent)
    , m_glyph(glyph)
    , m_role(role)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void GlyphLabel::setGlyph(Glyph glyph, ColorRole role)
{
    m_glyph = glyph;
    m_role = role;
    update();
}

QSize GlyphLabel::sizeHint() const
{
    const int height = fontMetrics().height();
    return { height, height };
}

void GlyphLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintGlyph(painter, m_glyph, rect(), colors().*m_role);
}

} // namespace coreliquid

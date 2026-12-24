#include "ui/CurveChart.h"

#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace coreliquid {

namespace {

    constexpr qreal kGrabRadius = 14;
    constexpr qreal kPointRadius = 5;

} // namespace

CurveChart::CurveChart(FanGroup group, const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_group(group)
    , m_title(title)
{
    setMouseTracking(false);
}

void CurveChart::setCurve(const Curve &curve)
{
    m_curve = curve;
    update();
}

QRectF CurveChart::plotArea() const
{
    // Room for the title above, and for the numbers left and below
    const QFontMetrics metrics = fontMetrics();
    const int number = metrics.horizontalAdvance(QStringLiteral("100"));
    return QRectF(rect()).adjusted(
        number + 9, metrics.height() + 10, -(number / 2 + 1), -(metrics.height() + 6));
}

QSize CurveChart::minimumSizeHint() const
{
    return { std::max(160, QFontMetrics(titleFont()).horizontalAdvance(m_title) + 8),
        std::max(160, fontMetrics().height() * 8) };
}

QFont CurveChart::titleFont() const
{
    QFont title = font();
    title.setBold(true);
    return title;
}

QPointF CurveChart::pointPosition(int index) const
{
    const QRectF area = plotArea();
    const CurvePoint &point = m_curve[index];
    return { area.left() + area.width() * point.temperature / 100.0,
        area.bottom() - area.height() * point.duty / 100.0 };
}

CurvePoint CurveChart::valueAt(const QPointF &position) const
{
    const QRectF area = plotArea();
    return { static_cast<int>(std::lround((position.x() - area.left()) * 100.0 / area.width())),
        static_cast<int>(std::lround((area.bottom() - position.y()) * 100.0 / area.height())) };
}

CurvePoint CurveChart::clampPoint(
    const Curve &curve, int index, CurvePoint requested, FanGroup group)
{
    const bool isLast = index == kCurvePoints - 1;
    const int lowest = index > 0 ? curve[index - 1].temperature + 1 : 0;
    const int highest = isLast ? kMaximumFullSpeedTemperature : curve[index + 1].temperature - 1;

    CurvePoint point;
    point.temperature = std::clamp(requested.temperature, lowest, std::max(lowest, highest));
    point.duty = isLast ? 100 : std::clamp(requested.duty, minimumDuty(group), 100);
    return point;
}

void CurveChart::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF area = plotArea();
    const QPalette colors = palette();
    QColor forbidden = colors.color(QPalette::Text);
    forbidden.setAlpha(45);
    QColor grid = colors.color(QPalette::Text);
    grid.setAlpha(40);
    QColor line = isEnabled() ? coreliquid::colors().accent : coreliquid::colors().mutedText;

    painter.setPen(colors.color(QPalette::Text));
    painter.setFont(titleFont());
    painter.drawText(QRectF(0, 0, width(), fontMetrics().height() + 6),
        Qt::AlignHCenter | Qt::AlignVCenter, m_title);
    painter.setFont(font());

    painter.fillRect(
        QRectF(area.left(), area.bottom() - area.height() * minimumDuty(m_group) / 100.0,
            area.width(), area.height() * minimumDuty(m_group) / 100.0),
        forbidden);

    const int textHeight = fontMetrics().height();
    const int widest = fontMetrics().horizontalAdvance(QStringLiteral("100"));
    // With a large font there is only room for every second number
    const int step = area.width() / 5 > widest + 2 ? 20 : 40;
    for (int value = 0; value <= 100; value += 20) {
        const qreal x = area.left() + area.width() * value / 100.0;
        const qreal y = area.bottom() - area.height() * value / 100.0;
        painter.setPen(grid);
        painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        painter.setPen(colors.color(QPalette::PlaceholderText));
        if (value % step == 0)
            painter.drawText(QRectF(x - widest, area.bottom() + 3, widest * 2, textHeight),
                Qt::AlignCenter, QString::number(value));
        painter.drawText(QRectF(0, y - textHeight / 2.0, area.left() - 5, textHeight),
            Qt::AlignRight | Qt::AlignVCenter, QString::number(value));
    }

    QPainterPath path;
    path.moveTo(area.left(), pointPosition(0).y());
    for (int i = 0; i < kCurvePoints; ++i)
        path.lineTo(pointPosition(i));
    path.lineTo(area.right(), pointPosition(kCurvePoints - 1).y());
    painter.setPen(QPen(line, 2));
    painter.drawPath(path);

    painter.setBrush(colors.color(QPalette::Base));
    for (int i = 0; i < kCurvePoints; ++i)
        painter.drawEllipse(pointPosition(i), kPointRadius, kPointRadius);

    if (m_dragged >= 0) {
        const CurvePoint &point = m_curve[m_dragged];
        painter.setPen(colors.color(QPalette::Text));
        painter.drawText(QRectF(area.left(), area.top(), area.width(), 20), Qt::AlignRight,
            tr("%1 °C → %2%").arg(point.temperature).arg(point.duty));
    }
}

void CurveChart::mousePressEvent(QMouseEvent *event)
{
    m_dragged = -1;
    qreal nearest = kGrabRadius;
    for (int i = 0; i < kCurvePoints; ++i) {
        const qreal distance = QLineF(event->position(), pointPosition(i)).length();
        if (distance <= nearest) {
            nearest = distance;
            m_dragged = i;
        }
    }
    update();
}

void CurveChart::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragged < 0)
        return;
    m_curve[m_dragged] = clampPoint(m_curve, m_dragged, valueAt(event->position()), m_group);
    update();
}

void CurveChart::mouseReleaseEvent(QMouseEvent *)
{
    if (m_dragged < 0)
        return;
    m_dragged = -1;
    update();
    emit curveEdited();
}

} // namespace coreliquid

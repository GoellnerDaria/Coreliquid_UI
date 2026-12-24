#include "ui/CurveChart.h"

#include "ui/Theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace coreliquid {

namespace {

    constexpr FanGroup kGroups[] = { FanGroup::Radiator, FanGroup::Waterblock, FanGroup::Pump };

    constexpr qreal kGrabRadius = 22; ///< Larger than a point looks, so it is easy to hit
    constexpr qreal kPointRadius = 6;
    constexpr qreal kSelectedRadius = 8;
    constexpr qreal kFocusRadius = 12;
    constexpr int kLargeStep = 5; ///< With Shift

    QString percent(int value)
    {
        return CurveChart::tr("%1 %").arg(value);
    }

    QString degrees(int value)
    {
        return CurveChart::tr("%1 °C").arg(value);
    }

} // namespace

QPen backgroundCurvePen(FanGroup group, const QColor &color)
{
    QPen pen(color, 2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    switch (group) {
    case FanGroup::Radiator:
        pen.setDashPattern({ 5, 2.5 });
        break;
    case FanGroup::Waterblock:
        pen.setDashPattern({ 1, 1.5 });
        break;
    case FanGroup::Pump:
        pen.setDashPattern({ 6, 2, 1, 2 });
        break;
    }
    return pen;
}

CurveChart::CurveChart(QWidget *parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    describe();
}

void CurveChart::setCurves(const FanCurves &curves)
{
    m_drag.reset();
    m_curves = curves;
    notify();
}

void CurveChart::setGroup(FanGroup group)
{
    cancelDrag();
    m_group = group;
    notify();
}

void CurveChart::setReadOnly(bool readOnly)
{
    if (m_readOnly == readOnly)
        return;
    cancelDrag();
    m_readOnly = readOnly;
    unsetCursor();
    // There is nothing to do here with the keyboard then
    if (readOnly && hasFocus())
        focusNextChild();
    setFocusPolicy(readOnly ? Qt::NoFocus : Qt::StrongFocus);
    notify();
}

void CurveChart::setApproximate(bool approximate)
{
    if (m_approximate == approximate)
        return;
    m_approximate = approximate;
    describe();
    update();
}

void CurveChart::selectPoint(int index)
{
    if (m_drag || index == m_selected)
        return;
    m_selected = std::clamp(index, 0, kCurvePoints - 1);
    notify();
}

void CurveChart::moveSelectedPoint(CurvePoint to)
{
    if (m_readOnly || m_drag)
        return;
    const Curve moved = movePoint(curve(), m_selected, to, m_group);
    if (moved == curve())
        return;
    m_curves.of(m_group) = moved;
    notify();
    emit edited();
}

void CurveChart::cancelDrag()
{
    if (!m_drag)
        return;
    m_curves.of(m_group) = m_drag->before;
    m_drag.reset();
    notify();
}

void CurveChart::finishDrag()
{
    const bool moved = m_drag->before != curve();
    m_drag.reset();
    if (moved)
        emit edited();
}

void CurveChart::setTemperature(std::optional<int> temperature)
{
    if (m_temperature == temperature)
        return;
    m_temperature = temperature;
    update();
}

void CurveChart::notify()
{
    describe();
    update();
    emit changed();
}

void CurveChart::describe()
{
    QStringList points;
    for (const CurvePoint &point : curve())
        points << tr("%1 at %2").arg(percent(point.duty), degrees(point.temperature));
    const QString all = tr("The points are %1.").arg(points.join(QStringLiteral(", ")));

    if (m_readOnly) {
        setAccessibleName(
            (m_approximate ? tr("%1 curve, approximate, read-only") : tr("%1 curve, read-only"))
                .arg(groupName(m_group)));
        setAccessibleDescription(all);
        return;
    }
    const CurvePoint point = curve()[m_selected];
    setAccessibleName(tr("%1 curve, point %2 of %3: %4 at %5")
            .arg(groupName(m_group))
            .arg(m_selected + 1)
            .arg(kCurvePoints)
            .arg(percent(point.duty), degrees(point.temperature)));
    setAccessibleDescription(tr("The arrow keys move the point, with Shift in larger steps. Page "
                                "Up and Page Down choose another point. %1")
            .arg(all));
}

QSize CurveChart::minimumSizeHint() const
{
    const int line = fontMetrics().height();
    return { std::max(300, line * 16), std::max(180, line * 10) };
}

QRectF CurveChart::plotArea() const
{
    // Room for the current temperature above, clear of a point at full speed, and for the
    // numbers left and below
    const QFontMetrics metrics = fontMetrics();
    return QRectF(rect()).adjusted(metrics.horizontalAdvance(percent(100)) + 8,
        metrics.height() + kFocusRadius + 2, -(metrics.horizontalAdvance(degrees(100)) / 2 + 1),
        -(metrics.height() + 6));
}

QPointF CurveChart::position(CurvePoint point) const
{
    const QRectF area = plotArea();
    return { area.left() + area.width() * point.temperature / 100.0,
        area.bottom() - area.height() * point.duty / 100.0 };
}

QPointF CurveChart::pointPosition(int index) const
{
    return position(curve()[index]);
}

CurvePoint CurveChart::valueAt(const QPointF &position) const
{
    const QRectF area = plotArea();
    return { qRound((position.x() - area.left()) * 100.0 / std::max(1.0, area.width())),
        qRound((area.bottom() - position.y()) * 100.0 / std::max(1.0, area.height())) };
}

std::optional<int> CurveChart::pointNear(const QPointF &position) const
{
    std::optional<int> nearest;
    qreal least = kGrabRadius;
    for (int i = 0; i < kCurvePoints; ++i) {
        const qreal distance = QLineF(position, pointPosition(i)).length();
        if (distance <= least) {
            least = distance;
            nearest = i;
        }
    }
    return nearest;
}

void CurveChart::mousePressEvent(QMouseEvent *event)
{
    if (m_readOnly || event->button() != Qt::LeftButton)
        return;
    const std::optional<int> point = pointNear(event->position());
    if (!point)
        return;
    selectPoint(*point);
    m_drag = Drag { curve(), pointPosition(*point) - event->position() };
}

void CurveChart::mouseMoveEvent(QMouseEvent *event)
{
    if (m_drag && !(event->buttons() & Qt::LeftButton))
        finishDrag(); // The release went elsewhere
    if (!m_drag) {
        if (!m_readOnly && pointNear(event->position()))
            setCursor(Qt::PointingHandCursor);
        else
            unsetCursor();
        return;
    }
    const Curve moved
        = movePoint(curve(), m_selected, valueAt(event->position() + m_drag->offset), m_group);
    if (moved == curve())
        return;
    m_curves.of(m_group) = moved;
    notify();
}

void CurveChart::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_drag && event->button() == Qt::LeftButton)
        finishDrag();
}

void CurveChart::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    if (m_readOnly || (modifiers & ~Qt::ShiftModifier)) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (m_drag) {
        if (event->key() == Qt::Key_Escape)
            cancelDrag();
        return;
    }

    const int step = modifiers & Qt::ShiftModifier ? kLargeStep : 1;
    CurvePoint to = curve()[m_selected];
    switch (event->key()) {
    case Qt::Key_Left:
        to.temperature -= step;
        break;
    case Qt::Key_Right:
        to.temperature += step;
        break;
    case Qt::Key_Down:
        to.duty -= step;
        break;
    case Qt::Key_Up:
        to.duty += step;
        break;
    case Qt::Key_PageUp:
        selectPoint(std::max(m_selected - 1, 0));
        return;
    case Qt::Key_PageDown:
        selectPoint(std::min(m_selected + 1, kCurvePoints - 1));
        return;
    case Qt::Key_Home:
        selectPoint(0);
        return;
    case Qt::Key_End:
        selectPoint(kCurvePoints - 1);
        return;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    moveSelectedPoint(to);
}

void CurveChart::hideEvent(QHideEvent *event)
{
    cancelDrag();
    QWidget::hideEvent(event);
}

void CurveChart::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF area = plotArea();
    if (!m_approximate)
        paintForbidden(painter, area);
    paintGrid(painter, area);
    for (FanGroup group : kGroups) {
        if (group == m_group)
            continue;
        painter.setPen(backgroundCurvePen(group, colors().inputBorder));
        paintCurve(painter, area, m_curves.of(group));
    }
    paintTemperature(painter, area);
    painter.setPen(QPen(colors().accent, 2.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    paintCurve(painter, area, curve());
    if (!m_readOnly)
        paintHandles(painter);
}

void CurveChart::paintForbidden(QPainter &painter, const QRectF &area) const
{
    QRectF forbidden = area;
    forbidden.setTop(position({ 0, minimumDuty(m_group) }).y());
    painter.fillRect(forbidden, colors().forbidden);
}

void CurveChart::paintGrid(QPainter &painter, const QRectF &area) const
{
    const QFontMetrics metrics = fontMetrics();
    const int widest = metrics.horizontalAdvance(degrees(100));
    // With a large font there is only room for every second number
    const int step = area.width() / 5 > widest + 6 ? 20 : 40;
    for (int value = 0; value <= 100; value += 20) {
        const QPointF at = position({ value, value });
        painter.setPen(QPen(colors().border, 1));
        painter.drawLine(QPointF(at.x(), area.top()), QPointF(at.x(), area.bottom()));
        painter.drawLine(QPointF(area.left(), at.y()), QPointF(area.right(), at.y()));
        painter.setPen(colors().mutedText);
        if (value % step == 0)
            painter.drawText(
                QRectF(at.x() - widest, area.bottom() + 5, widest * 2, metrics.height()),
                Qt::AlignCenter, degrees(value));
        painter.drawText(
            QRectF(0, at.y() - metrics.height() / 2.0, area.left() - 8, metrics.height()),
            Qt::AlignRight | Qt::AlignVCenter, percent(value));
    }
}

void CurveChart::paintTemperature(QPainter &painter, const QRectF &area) const
{
    const QFontMetrics metrics = fontMetrics();
    const QString text = m_approximate ? tr("approximate") : tr("not allowed");
    // In the corner that curves leave free, as each reaches full speed before it
    QRectF note(0, 0, metrics.horizontalAdvance(text) + 1, metrics.height());
    note.moveBottomRight(area.bottomRight() - QPointF(8, 4));

    if (m_temperature) {
        const qreal x = position({ std::clamp(*m_temperature, 0, 100), 0 }).x();
        const QString now = tr("now %1").arg(degrees(*m_temperature));
        // Above the plot, where no curve gets in its way
        QRectF label(0, 0, metrics.horizontalAdvance(now) + 1, metrics.height());
        label.moveLeft(std::clamp(x - label.width() / 2, 0.0, width() - label.width()));
        painter.setPen(QPen(colors().text, 1.5));
        painter.drawLine(QPointF(x, label.bottom() + 1), QPointF(x, area.bottom()));
        painter.drawText(label, Qt::AlignCenter, now);
        if (x > note.left() - 6 && x < note.right() + 6)
            note.moveRight(x - 6);
    }
    painter.setPen(colors().mutedText);
    painter.drawText(note, Qt::AlignCenter, text);
}

void CurveChart::paintCurve(QPainter &painter, const QRectF &area, const Curve &curve) const
{
    QPainterPath path(QPointF(area.left(), position(curve.front()).y()));
    for (const CurvePoint &point : curve)
        path.lineTo(position(point));
    path.lineTo(area.right(), position(curve.back()).y());
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
}

void CurveChart::paintHandles(QPainter &painter) const
{
    const QPen outline(colors().accent, 2);
    painter.setPen(outline);
    painter.setBrush(colors().card);
    for (int i = 0; i < kCurvePoints; ++i) {
        if (i != m_selected)
            painter.drawEllipse(pointPosition(i), kPointRadius, kPointRadius);
    }
    // Last, so that a neighbour never covers it
    const QPointF selected = pointPosition(m_selected);
    if (hasFocus())
        painter.drawEllipse(selected, kFocusRadius, kFocusRadius);
    painter.setBrush(colors().accent);
    painter.drawEllipse(selected, kSelectedRadius - 1, kSelectedRadius - 1);
}

} // namespace coreliquid

#pragma once

// The curves of a profile: one of them to work on, the other two faintly behind it.
// Painted by hand: this is the only chart in the app, not worth loading QtCharts for.

#include "core/Curve.h"

#include <QWidget>

#include <optional>

class QPen;

namespace coreliquid {

/// The line of a curve that isn't the one being worked on. Each group has its own dashes,
/// which the switch above the chart repeats.
QPen backgroundCurvePen(FanGroup group, const QColor &color);

class CurveChart : public QWidget {
    Q_OBJECT

public:
    explicit CurveChart(QWidget *parent = nullptr);

    const FanCurves &curves() const { return m_curves; }
    FanGroup group() const { return m_group; }
    int selectedPoint() const { return m_selected; }
    /// The curve that is being worked on, and the selected point of it.
    const Curve &curve() const { return m_curves.of(m_group); }
    CurvePoint point() const { return curve()[m_selected]; }

    /// Each of these ends a drag without reporting it.
    void setCurves(const FanCurves &curves);
    void setGroup(FanGroup group);
    void setReadOnly(bool readOnly);

    /// Says so in the chart, instead of showing where a point isn't allowed.
    void setApproximate(bool approximate);

    void selectPoint(int index);
    /// Moves the selected point as far as its limits allow, and reports it as an edit.
    void moveSelectedPoint(CurvePoint to);
    /// Puts a point that is being dragged back to where it was.
    void cancelDrag();

    /// Empty while there is no reading.
    void setTemperature(std::optional<int> temperature);

    QPointF pointPosition(int index) const;

    /// It takes all the room there is, but nothing should scroll just to make it larger.
    QSize sizeHint() const override { return minimumSizeHint(); }
    QSize minimumSizeHint() const override;

signals:
    /// The curves, the group or the selected point are others now. Also while dragging.
    void changed();
    /// The user has finished moving a point.
    void edited();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    /// While the mouse button is down on the selected point.
    struct Drag {
        Curve before;
        QPointF offset; ///< From the mouse to the middle of the point
    };

    QRectF plotArea() const;
    QPointF position(CurvePoint point) const;
    CurvePoint valueAt(const QPointF &position) const;
    std::optional<int> pointNear(const QPointF &position) const;
    void finishDrag();
    void notify();
    void describe();

    void paintGrid(QPainter &painter, const QRectF &area) const;
    void paintForbidden(QPainter &painter, const QRectF &area) const;
    void paintTemperature(QPainter &painter, const QRectF &area) const;
    void paintCurve(QPainter &painter, const QRectF &area, const Curve &curve) const;
    void paintHandles(QPainter &painter) const;

    FanCurves m_curves = defaultFanCurves();
    FanGroup m_group = FanGroup::Radiator;
    int m_selected = 0;
    bool m_readOnly = false;
    bool m_approximate = false;
    std::optional<int> m_temperature;
    std::optional<Drag> m_drag;
};

} // namespace coreliquid

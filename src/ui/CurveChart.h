#pragma once

// One temperature to speed curve, edited by dragging its points. Painted by
// hand: this is the only chart in the app, not worth loading QtCharts for.

#include "core/Curve.h"

#include <QWidget>

namespace coreliquid {

class CurveChart : public QWidget {
    Q_OBJECT

public:
    CurveChart(FanGroup group, const QString &title, QWidget *parent = nullptr);

    const Curve &curve() const { return m_curve; }
    void setCurve(const Curve &curve);

    QPointF pointPosition(int index) const;

    /// The nearest position a point may take: between its neighbours, above the
    /// group's minimum speed, and with the last point at full speed.
    static CurvePoint clampPoint(
        const Curve &curve, int index, CurvePoint requested, FanGroup group);

    QSize sizeHint() const override { return { 240, 180 }; }
    QSize minimumSizeHint() const override;

signals:
    /// The user finished dragging a point.
    void curveEdited();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRectF plotArea() const;
    QFont titleFont() const;
    CurvePoint valueAt(const QPointF &position) const;

    FanGroup m_group;
    QString m_title;
    Curve m_curve { };
    int m_dragged = -1;
};

} // namespace coreliquid

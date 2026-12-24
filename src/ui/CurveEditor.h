#pragma once

// Edits the curves of a profile: the chart, the switch between the groups, and the
// selected point as numbers. It holds the curves and reports each finished edit. What
// becomes of them is up to its owner.

#include "core/Curve.h"

#include <QWidget>

#include <optional>

class QLabel;
class QSpinBox;

namespace coreliquid {

class CurveChart;

class CurveEditor : public QWidget {
    Q_OBJECT

public:
    explicit CurveEditor(QWidget *parent = nullptr);

    /// With every finished edit in it, but not one that is still going on.
    const FanCurves &curves() const { return m_curves; }

    /// The group and the selected point stay. Passing the curves it already has is
    /// harmless at any time, even in the middle of a drag or while a value is typed.
    void setCurves(const FanCurves &curves);

    /// Forgets a drag or a typed value that isn't finished.
    void cancelEdit();

    /// Takes a typed value as if it had been left, and forgets a drag.
    void finishEdit();

    /// A value is being typed that would change the curves.
    bool hasUnfinishedEntry() const;

    /// Moves the focus there, unless the curves can only be looked at.
    void focusChart();

    /// The curves can only be looked at.
    void setReadOnly(bool readOnly);

    /// The curves are only roughly known and not made here: they are labelled so, and the
    /// chart leaves out the limits, which don't apply to them.
    void setApproximate(bool approximate);

    /// Marked in the chart. Empty while there is no reading.
    void setTemperature(std::optional<int> temperature);

signals:
    /// The user has moved a point. The curves are always valid.
    void edited(const FanCurves &curves);
    /// hasUnfinishedEntry() may have changed.
    void entryChanged();

private:
    QWidget *createSwitch();
    QWidget *createValues();
    void showPoint();

    FanCurves m_curves = defaultFanCurves();
    CurveChart *m_chart;
    QWidget *m_values = nullptr;
    QLabel *m_point = nullptr;
    QSpinBox *m_temperature = nullptr;
    QSpinBox *m_duty = nullptr;
    QLabel *m_limits = nullptr;
};

} // namespace coreliquid

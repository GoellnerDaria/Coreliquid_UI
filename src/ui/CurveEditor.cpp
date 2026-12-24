#include "ui/CurveEditor.h"

#include "ui/CurveChart.h"
#include "ui/Theme.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace coreliquid {

namespace {

    /// The line a group has in the chart, so that the switch is also the legend.
    class LineEngine : public QIconEngine {
    public:
        LineEngine(FanGroup group, bool selected)
            : m_group(group)
            , m_selected(selected)
        {
        }

        void paint(QPainter *painter, const QRect &rect, QIcon::Mode, QIcon::State) override
        {
            // Drawn for a height of 16
            const qreal scale = rect.height() / 16.0;
            painter->save();
            painter->translate(rect.topLeft());
            painter->scale(scale, scale);
            painter->setPen(m_selected ? QPen(colors().accent, 3)
                                       : backgroundCurvePen(m_group, colors().mutedText));
            // Ends early, for some distance to the text
            painter->drawLine(QPointF(0, 8), QPointF(rect.width() / scale - 4, 8));
            painter->restore();
        }

        QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
        {
            QPixmap pixmap(size);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            paint(&painter, QRect(QPoint(), size), mode, state);
            return pixmap;
        }

        QIconEngine *clone() const override { return new LineEngine(*this); }

    private:
        FanGroup m_group;
        bool m_selected;
    };

    /// Takes any number while it is typed, and hands it over on Enter or when left. The
    /// limits of a point depend on the others, so they are applied to the finished value.
    class ValueBox : public QSpinBox {
    public:
        explicit ValueBox(QWidget *parent)
            : QSpinBox(parent)
        {
            setRange(0, 100);
            setKeyboardTracking(false);
            setButtonSymbols(QAbstractSpinBox::NoButtons);
            setAlignment(Qt::AlignRight);
        }

    protected:
        // Scrolling the page must not change a value on the way
        void wheelEvent(QWheelEvent *event) override { event->ignore(); }
    };

} // namespace

CurveEditor::CurveEditor(QWidget *parent)
    : QWidget(parent)
{
    // Created in the order Tab goes through them
    QWidget *groups = createSwitch();
    m_chart = new CurveChart(this);
    m_values = createValues();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(groups, 0, Qt::AlignLeft);
    layout->addWidget(m_chart, 1);
    layout->addWidget(m_values);

    connect(m_chart, &CurveChart::changed, this, &CurveEditor::showPoint);
    connect(m_chart, &CurveChart::edited, this, [this] {
        m_curves = m_chart->curves();
        emit edited(m_curves);
    });
    m_chart->setCurves(m_curves);
}

QWidget *CurveEditor::createSwitch()
{
    auto *row = new QWidget(this);
    row->setAccessibleName(tr("Curve to show"));
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    const struct {
        FanGroup group;
        QString name;
    } entries[] = {
        { FanGroup::Radiator, tr("Radiator") },
        { FanGroup::Waterblock, tr("Waterblock") },
        { FanGroup::Pump, tr("Pump") },
    };
    for (const auto &entry : entries) {
        auto *button = new QRadioButton(entry.name, row);
        button->setIconSize({ 28, 16 });
        const auto showState = [button, group = entry.group](bool selected) {
            button->setIcon(QIcon(new LineEngine(group, selected)));
        };
        button->setChecked(entry.group == FanGroup::Radiator);
        showState(button->isChecked());
        connect(
            button, &QRadioButton::toggled, this, [this, showState, group = entry.group](bool on) {
                showState(on);
                if (on)
                    m_chart->setGroup(group);
            });
        layout->addWidget(button);
    }
    return row;
}

QWidget *CurveEditor::createValues()
{
    auto *row = new QWidget(this);
    m_point = new QLabel(row);
    m_temperature = new ValueBox(row);
    m_duty = new ValueBox(row);
    m_limits = new QLabel(row);
    m_limits->setProperty("caption", true);
    m_limits->setWordWrap(true);

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(m_point);
    layout->addWidget(m_temperature);
    layout->addWidget(new QLabel(tr("°C"), row));
    layout->addSpacing(8);
    layout->addWidget(m_duty);
    layout->addWidget(new QLabel(tr("%"), row));
    layout->addSpacing(8);
    layout->addWidget(m_limits, 1);

    // Whatever comes of it is shown, also when the limits leave the point where it was
    connect(m_temperature, &QSpinBox::valueChanged, this, [this](int temperature) {
        const Curve &curve = m_chart->curves().of(m_chart->group());
        m_chart->moveSelectedPoint({ temperature, curve[m_chart->selectedPoint()].duty });
        showPoint();
    });
    connect(m_duty, &QSpinBox::valueChanged, this, [this](int duty) {
        const Curve &curve = m_chart->curves().of(m_chart->group());
        m_chart->moveSelectedPoint({ curve[m_chart->selectedPoint()].temperature, duty });
        showPoint();
    });
    for (const QSpinBox *box : { m_temperature, m_duty })
        connect(box->findChild<QLineEdit *>(), &QLineEdit::textEdited, this,
            &CurveEditor::entryChanged);
    return row;
}

void CurveEditor::showPoint()
{
    const int index = m_chart->selectedPoint();
    const Curve &curve = m_chart->curves().of(m_chart->group());
    const PointLimits limits = pointLimits(curve, index, m_chart->group());
    const bool isLast = index == kCurvePoints - 1;

    m_point->setText(tr("Point %1:").arg(index + 1));
    const QSignalBlocker temperatureBlocker(m_temperature);
    const QSignalBlocker dutyBlocker(m_duty);
    m_temperature->setValue(curve[index].temperature);
    m_temperature->setAccessibleName(tr("Temperature of point %1 in °C").arg(index + 1));
    m_duty->setValue(curve[index].duty);
    m_duty->setAccessibleName(tr("Speed of point %1 in percent").arg(index + 1));
    m_duty->setEnabled(!isLast);

    const QString range = tr("%1 to %2 °C");
    const QString temperatures
        = range.arg(limits.lowest.temperature).arg(limits.highest.temperature);
    m_limits->setText(isLast
            ? tr("Possible here: %1, always 100 %").arg(temperatures)
            : tr("Possible here: %1, %2 to 100 %").arg(temperatures).arg(limits.lowest.duty));
    m_temperature->setAccessibleDescription(m_limits->text());
    m_duty->setAccessibleDescription(m_limits->text());
    emit entryChanged();
}

void CurveEditor::setCurves(const FanCurves &curves)
{
    if (curves == m_curves)
        return;
    m_curves = curves;
    m_chart->setCurves(curves);
}

void CurveEditor::cancelEdit()
{
    m_chart->cancelDrag();
    showPoint();
}

void CurveEditor::finishEdit()
{
    m_chart->cancelDrag();
    m_temperature->interpretText();
    m_duty->interpretText();
}

bool CurveEditor::hasUnfinishedEntry() const
{
    const FanGroup group = m_chart->group();
    const Curve &curve = m_chart->curves().of(group);
    const int index = m_chart->selectedPoint();
    // An empty field goes back to the value it had
    const auto typed = [](const QSpinBox *box, int before) {
        bool isNumber = false;
        const int value = box->cleanText().toInt(&isNumber);
        return isNumber ? value : before;
    };
    const CurvePoint to { typed(m_temperature, curve[index].temperature),
        typed(m_duty, curve[index].duty) };
    return movePoint(curve, index, to, group) != curve;
}

void CurveEditor::focusChart()
{
    if (m_chart->focusPolicy() != Qt::NoFocus)
        m_chart->setFocus();
}

void CurveEditor::setReadOnly(bool readOnly)
{
    m_chart->setReadOnly(readOnly);
    m_values->setHidden(readOnly);
}

void CurveEditor::setApproximate(bool approximate)
{
    m_chart->setApproximate(approximate);
}

void CurveEditor::setTemperature(std::optional<int> temperature)
{
    m_chart->setTemperature(temperature);
}

} // namespace coreliquid

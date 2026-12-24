// The curve editor on its own: what the mouse, the keys and typed values do to the curves.

#include "ui/CurveChart.h"
#include "ui/CurveEditor.h"
#include "ui/Theme.h"

#include <QAccessible>
#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTest>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <memory>

using namespace coreliquid;

namespace {

void moveMouse(QWidget &widget, const QPointF &to, Qt::MouseButtons buttons)
{
    QMouseEvent move(QEvent::MouseMove, to, widget.mapToGlobal(to), Qt::NoButton, buttons, { });
    QCoreApplication::sendEvent(&widget, &move);
}

/// The editor in a window, between two other controls.
struct Fixture {
    Fixture()
    {
        auto *layout = new QVBoxLayout(&window);
        layout->addWidget(&before);
        layout->addWidget(&editor);
        layout->addWidget(&after);
        window.resize(640, 480);
        window.show();
        window.activateWindow();
        // Only then do controls learn that they have the focus
        active = QTest::qWaitForWindowActive(&window);
        chart = editor.findChild<CurveChart *>();
        temperature = editor.findChildren<QSpinBox *>().at(0);
        duty = editor.findChildren<QSpinBox *>().at(1);
    }

    QRadioButton *choice(const char *name) const
    {
        for (auto *button : editor.findChildren<QRadioButton *>()) {
            if (button->text() == QLatin1String(name))
                return button;
        }
        return nullptr;
    }

    QString shown() const
    {
        return QStringLiteral("%1 %2:%3")
            .arg(editor.findChild<QLabel *>()->text(), temperature->text(), duty->text());
    }

    void press(int point, const QPoint &beside = { })
    {
        start = chart->pointPosition(point).toPoint() + beside;
        QTest::mousePress(chart, Qt::LeftButton, { }, start);
    }
    /// In °C and %, from where the mouse was pressed.
    void drag(double degrees, double percent)
    {
        const QPointF origin = chart->pointPosition(6);
        const CurvePoint last = chart->curves().of(chart->group())[6];
        const QPointF floor = chart->pointPosition(0);
        const CurvePoint first = chart->curves().of(chart->group())[0];
        const QPointF unit((origin.x() - floor.x()) / (last.temperature - first.temperature),
            (origin.y() - floor.y()) / (last.duty - first.duty));
        end = start + QPointF(unit.x() * degrees, unit.y() * percent);
        moveMouse(*chart, end, Qt::LeftButton);
    }
    void release() { QTest::mouseRelease(chart, Qt::LeftButton, { }, end.toPoint()); }

    bool active = false;
    QWidget window;
    QPushButton before;
    CurveEditor editor;
    QPushButton after;
    CurveChart *chart;
    QSpinBox *temperature;
    QSpinBox *duty;
    QSignalSpy edited { &editor, &CurveEditor::edited };
    QPoint start;
    QPointF end;
};

} // namespace

class TestCurveEditor : public QObject {
    Q_OBJECT

    std::unique_ptr<Theme> m_theme;

private slots:
    void initTestCase() { m_theme = std::make_unique<Theme>(); }

    void dragMovesThePointAndIsReportedOnceAtTheEnd()
    {
        Fixture f;
        QVERIFY(f.active);
        f.press(2);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 50:45"));
        f.drag(4, 10);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 54:55"));
        QCOMPARE(f.edited.size(), 0);
        QCOMPARE(f.editor.curves(), defaultFanCurves());
        f.drag(-4, 20);
        f.release();
        QCOMPARE(f.edited.size(), 1);
        FanCurves expected = defaultFanCurves();
        expected.radiator[2] = { 46, 65 };
        QCOMPARE(f.editor.curves(), expected);
        QCOMPARE(f.edited.first().first().value<FanCurves>(), expected);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 46:65"));
    }

    void pointCanBeGrabbedBesideItWithoutJumping()
    {
        Fixture f;
        QVERIFY(f.active);
        f.press(2, { 11, 11 });
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 50:45"));
        f.drag(0, 0);
        f.release();
        QCOMPARE(f.edited.size(), 0);
        QCOMPARE(f.editor.curves(), defaultFanCurves());
    }

    void unfinishedDragCanBeDropped()
    {
        Fixture f;
        QVERIFY(f.active);
        f.press(2);
        f.drag(4, 10);
        QTest::keyClick(f.chart, Qt::Key_Escape);
        f.release();
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 50:45"));

        f.press(2);
        f.drag(4, 10);
        f.editor.cancelEdit();
        f.release();
        QCOMPARE(f.editor.curves(), defaultFanCurves());
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 50:45"));
        QCOMPARE(f.edited.size(), 0);
    }

    void otherMouseButtonsDoNothing()
    {
        Fixture f;
        QVERIFY(f.active);
        QTest::mousePress(f.chart, Qt::RightButton, { }, f.chart->pointPosition(2).toPoint());
        moveMouse(*f.chart, { 0, 0 }, Qt::RightButton);
        QCOMPARE(f.shown(), QStringLiteral("Point 1: 30:25"));
    }

    void arrowKeysMoveThePoint()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->setFocus();
        QTest::keyClick(f.chart, Qt::Key_PageDown);
        QCOMPARE(f.shown(), QStringLiteral("Point 2: 40:35"));
        QTest::keyClick(f.chart, Qt::Key_Right);
        QTest::keyClick(f.chart, Qt::Key_Up);
        QCOMPARE(f.shown(), QStringLiteral("Point 2: 41:36"));
        QTest::keyClick(f.chart, Qt::Key_Left, Qt::ShiftModifier);
        QTest::keyClick(f.chart, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(f.shown(), QStringLiteral("Point 2: 36:31"));
        QCOMPARE(f.edited.size(), 4);

        // Against its neighbour, where nothing changes any more
        QTest::keyClick(f.chart, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(f.shown(), QStringLiteral("Point 2: 31:31"));
        QTest::keyClick(f.chart, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(f.edited.size(), 5);

        QTest::keyClick(f.chart, Qt::Key_End);
        QTest::keyClick(f.chart, Qt::Key_Down);
        QTest::keyClick(f.chart, Qt::Key_PageDown);
        QCOMPARE(f.shown(), QStringLiteral("Point 7: 80:100"));
        QTest::keyClick(f.chart, Qt::Key_PageUp);
        QCOMPARE(f.shown(), QStringLiteral("Point 6: 75:85"));
        QTest::keyClick(f.chart, Qt::Key_Home);
        QCOMPARE(f.shown(), QStringLiteral("Point 1: 30:25"));
        QCOMPARE(f.edited.size(), 5);
    }

    void tabPassesThroughAndLeaves()
    {
        Fixture f;
        QVERIFY(f.active);
        f.before.setFocus();
        const QList<QWidget *> expected { f.choice("Radiator"), f.chart, f.temperature, f.duty,
            &f.after };
        for (QWidget *widget : expected) {
            QTest::keyClick(f.window.focusWidget(), Qt::Key_Tab);
            QCOMPARE(f.window.focusWidget(), widget);
        }
        for (int i = 0; i < 4; ++i)
            QTest::keyClick(f.window.focusWidget(), Qt::Key_Backtab);
        QCOMPARE(f.window.focusWidget(), f.choice("Radiator"));
    }

    void typedValueCountsOnlyWhenFinished()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->selectPoint(2);
        f.temperature->setFocus();
        f.temperature->selectAll();
        QTest::keyClicks(f.temperature, QStringLiteral("4"));
        QCOMPARE(f.temperature->text(), QStringLiteral("4"));
        QCOMPARE(f.edited.size(), 0);
        QTest::keyClicks(f.temperature, QStringLiteral("5"));
        QCOMPARE(f.edited.size(), 0);
        QTest::keyClick(f.temperature, Qt::Key_Return);
        QCOMPARE(f.edited.size(), 1);
        QCOMPARE(f.editor.curves().radiator[2], CurvePoint({ 45, 45 }));

        QTest::keyClick(f.temperature, Qt::Key_Tab);
        QTest::keyClicks(f.duty, QStringLiteral("5"));
        QCOMPARE(f.duty->text(), QStringLiteral("5"));
        QTest::keyClicks(f.duty, QStringLiteral("8"));
        QTest::keyClick(f.duty, Qt::Key_Tab);
        QCOMPARE(f.edited.size(), 2);
        QCOMPARE(f.editor.curves().radiator[2], CurvePoint({ 45, 58 }));
    }

    void typedValueOutsideTheLimitsBecomesTheNearestPossible()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->selectPoint(2);
        f.temperature->setFocus();
        f.temperature->selectAll();
        QTest::keyClicks(f.temperature, QStringLiteral("90"));
        QCOMPARE(f.temperature->text(), QStringLiteral("90"));
        QTest::keyClick(f.temperature, Qt::Key_Return);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 59:45"));

        // Also when that is where it already was
        f.temperature->selectAll();
        QTest::keyClicks(f.temperature, QStringLiteral("99"));
        QTest::keyClick(f.temperature, Qt::Key_Return);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 59:45"));
        QCOMPARE(f.edited.size(), 1);

        // Nothing typed at all
        f.temperature->selectAll();
        QTest::keyClick(f.temperature, Qt::Key_Delete);
        QTest::keyClick(f.temperature, Qt::Key_Tab);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 59:45"));
        QCOMPARE(f.edited.size(), 1);
    }

    void lastPointHasNoSpeedToType()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->selectPoint(6);
        QVERIFY(!f.duty->isEnabled());
        QVERIFY(f.temperature->isEnabled());
        f.chart->selectPoint(5);
        QVERIFY(f.duty->isEnabled());
    }

    void scrollingOverAValueLeavesItAlone()
    {
        Fixture f;
        QVERIFY(f.active);
        f.temperature->setFocus();
        const QPointF at = f.temperature->rect().center();
        QWheelEvent wheel(at, f.temperature->mapToGlobal(at), { }, { 0, 120 }, Qt::NoButton, { },
            Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(f.temperature, &wheel);
        QCOMPARE(f.shown(), QStringLiteral("Point 1: 30:25"));
    }

    void switchWorksByKeyboardAndKeepsThePoint()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->selectPoint(3);
        f.choice("Radiator")->setFocus();
        QTest::keyClick(f.choice("Radiator"), Qt::Key_Right);
        QTest::keyClick(f.choice("Waterblock"), Qt::Key_Right);
        QVERIFY(f.choice("Pump")->isChecked());
        QCOMPARE(f.chart->group(), FanGroup::Pump);
        QCOMPARE(f.shown(), QStringLiteral("Point 4: 60:85"));

        QTest::keyClick(f.choice("Pump"), Qt::Key_Tab);
        QTest::keyClick(f.chart, Qt::Key_Up);
        FanCurves expected = defaultFanCurves();
        expected.pump[3].duty = 86;
        QCOMPARE(f.editor.curves(), expected);
        QCOMPARE(f.edited.size(), 1);
        f.choice("Waterblock")->click();
        QCOMPARE(f.shown(), QStringLiteral("Point 4: 60:60"));
    }

    void refreshWithTheSameCurvesDisturbsNothing()
    {
        Fixture f;
        QVERIFY(f.active);
        const auto refresh = [&f](int temperature) {
            f.editor.setCurves(defaultFanCurves());
            f.editor.setReadOnly(false);
            f.editor.setTemperature(temperature);
        };
        f.press(2);
        f.drag(4, 10);
        refresh(50);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 54:55"));
        f.drag(0, 0);
        f.release();
        QCOMPARE(f.edited.size(), 0);

        f.temperature->setFocus();
        f.temperature->selectAll();
        QTest::keyClicks(f.temperature, QStringLiteral("4"));
        refresh(51);
        QTest::keyClicks(f.temperature, QStringLiteral("3"));
        QTest::keyClick(f.temperature, Qt::Key_Return);
        QCOMPARE(f.shown(), QStringLiteral("Point 3: 43:45"));
    }

    void newCurvesKeepTheGroupAndThePoint()
    {
        Fixture f;
        QVERIFY(f.active);
        f.choice("Pump")->click();
        f.chart->selectPoint(4);
        FanCurves other = defaultFanCurves();
        other.pump[4] = { 66, 77 };
        f.editor.setCurves(other);
        QCOMPARE(f.shown(), QStringLiteral("Point 5: 66:77"));
        QCOMPARE(f.edited.size(), 0);
        // Back to what was saved, as a discarded edit needs
        QTest::keyClick(f.chart, Qt::Key_Up);
        f.editor.setCurves(other);
        QCOMPARE(f.shown(), QStringLiteral("Point 5: 66:77"));
    }

    void readOnlyCurvesCannotBeChanged()
    {
        Fixture f;
        QVERIFY(f.active);
        f.chart->setFocus();
        f.press(2);
        f.drag(4, 10);
        f.editor.setReadOnly(true);
        f.drag(8, 10);
        f.release();
        QVERIFY(f.window.focusWidget() != f.chart);
        QCOMPARE(f.chart->focusPolicy(), Qt::NoFocus);
        QVERIFY(!f.temperature->isVisible());
        QVERIFY(!f.duty->isVisible());
        QTest::keyClick(f.chart, Qt::Key_Up);
        f.press(3);
        f.drag(4, 10);
        f.release();
        QCOMPARE(f.chart->curves(), defaultFanCurves());
        QCOMPARE(f.edited.size(), 0);
        // The curves can still be looked at
        f.choice("Pump")->click();
        QCOMPARE(f.chart->group(), FanGroup::Pump);
    }

    void approximateCurvesAreLabelledAndHaveNoForbiddenArea()
    {
        Fixture f;
        f.editor.setReadOnly(true);
        // Clear of the curves, the grid and the note
        const QPointF origin = f.chart->pointPosition(0);
        const QPoint below(int(origin.x()) - 20, int(origin.y()) + 15);
        const auto background = [&] { return f.chart->grab().toImage().pixelColor(below); };
        QCOMPARE(background(), colors().forbidden);

        f.editor.setApproximate(true);
        QVERIFY(background() != colors().forbidden);
        QCOMPARE(f.chart->accessibleName(),
            QStringLiteral("Radiator fans curve, approximate, read-only"));

        f.editor.setApproximate(false);
        QCOMPARE(background(), colors().forbidden);
        QCOMPARE(f.chart->accessibleName(), QStringLiteral("Radiator fans curve, read-only"));
    }

    void becomingReadOnlyDropsATypedValue()
    {
        Fixture f;
        QVERIFY(f.active);
        f.temperature->setFocus();
        f.temperature->selectAll();
        QTest::keyClicks(f.temperature, QStringLiteral("12"));
        f.editor.setReadOnly(true);
        QCOMPARE(f.edited.size(), 0);
        f.editor.setReadOnly(false);
        QCOMPARE(f.shown(), QStringLiteral("Point 1: 30:25"));
    }

    void screenReadersHearThePoint()
    {
        Fixture f;
        QVERIFY(f.active);
        QAccessibleInterface *spoken = QAccessible::queryAccessibleInterface(f.chart);
        f.chart->selectPoint(2);
        QCOMPARE(spoken->text(QAccessible::Name),
            QStringLiteral("Radiator fans curve, point 3 of 7: 45 % at 50 °C"));
        QTest::keyClick(f.chart, Qt::Key_Up);
        QVERIFY(spoken->text(QAccessible::Name).endsWith(QStringLiteral("46 % at 50 °C")));
        QVERIFY(spoken->text(QAccessible::Description).contains(QStringLiteral("arrow keys")));
        QCOMPARE(QAccessible::queryAccessibleInterface(f.temperature)->text(QAccessible::Name),
            QStringLiteral("Temperature of point 3 in °C"));

        f.editor.setReadOnly(true);
        QCOMPARE(spoken->text(QAccessible::Name), QStringLiteral("Radiator fans curve, read-only"));
        QVERIFY(spoken->text(QAccessible::Description).contains(QStringLiteral("100 % at 80 °C")));
        QVERIFY(QAccessible::queryAccessibleInterface(f.choice("Radiator"))->state().checked);
    }

    void nothingTheUserDoesBreaksACurve()
    {
        Fixture f;
        QVERIFY(f.active);
        QRandomGenerator random(56);
        const QList<QRadioButton *> choices = f.editor.findChildren<QRadioButton *>();
        constexpr Qt::Key kKeys[] = { Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down };
        for (int step = 0; step < 1500; ++step) {
            f.chart->selectPoint(random.bounded(kCurvePoints));
            switch (random.bounded(4)) {
            case 0:
                choices[random.bounded(3)]->click();
                break;
            case 1:
                QTest::keyClick(f.chart, kKeys[random.bounded(4)],
                    random.bounded(2) ? Qt::ShiftModifier : Qt::NoModifier);
                break;
            case 2: {
                QSpinBox *box = random.bounded(2) ? f.temperature : f.duty;
                if (!box->isEnabled())
                    break;
                box->selectAll();
                QTest::keyClicks(box, QString::number(random.bounded(200)));
                QTest::keyClick(box, Qt::Key_Return);
                break;
            }
            case 3:
                f.press(random.bounded(kCurvePoints));
                f.end = QPointF(random.bounded(-500, 1500), random.bounded(-500, 1500));
                moveMouse(*f.chart, f.end, Qt::LeftButton);
                f.release();
                break;
            }
            QCOMPARE(validateCurves(f.editor.curves()), QString());
            QCOMPARE(f.chart->curves(), f.editor.curves());
        }
        QVERIFY(f.edited.size() > 500);
    }
};

QTEST_MAIN(TestCurveEditor)
#include "tst_curveeditor.moc"

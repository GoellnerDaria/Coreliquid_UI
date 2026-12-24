// The curves of the built-in modes, as shown and as copied into a custom profile.

#include "core/BuiltinCurves.h"

#include <QTest>

using namespace coreliquid;

namespace {

constexpr FanGroup kGroups[] = { FanGroup::Radiator, FanGroup::Waterblock, FanGroup::Pump };

/// What a curve gives, straight between its points and level outside them.
double dutyAt(const Curve &curve, double temperature)
{
    if (temperature <= curve.front().temperature)
        return curve.front().duty;
    for (int i = 1; i < kCurvePoints; ++i) {
        const CurvePoint &from = curve[i - 1];
        const CurvePoint &to = curve[i];
        if (temperature <= to.temperature)
            return from.duty
                + (to.duty - from.duty) * (temperature - from.temperature)
                / (to.temperature - from.temperature);
    }
    return curve.back().duty;
}

void addModesWithCurves()
{
    QTest::addColumn<Mode>("mode");
    QTest::newRow("Silent") << Mode::Silent;
    QTest::newRow("Balance") << Mode::Balance;
    QTest::newRow("Game") << Mode::Game;
}

} // namespace

class TestBuiltinCurves : public QObject {
    Q_OBJECT

private slots:
    void onlyThreeModesHaveKnownCurves()
    {
        for (Mode mode : { Mode::Default, Mode::Smart, Mode::Customize }) {
            QVERIFY(!builtinCurves(mode));
            QVERIFY(!customCurvesLike(mode));
        }
    }

    void shownCurvesGoThroughThePointsInThePictures_data()
    {
        QTest::addColumn<Mode>("mode");
        QTest::addColumn<FanGroup>("group");
        QTest::addColumn<QList<QPoint>>("points");
        const auto row = [](const char *name, Mode mode, FanGroup group, QList<QPoint> points) {
            QTest::newRow(name) << mode << group << points;
        };
        // Every dot in the pictures, and the level parts before the first and after the last
        row("silent radiator", Mode::Silent, FanGroup::Radiator,
            { { 20, 0 }, { 49, 0 }, { 50, 28 }, { 60, 35 }, { 80, 50 }, { 90, 70 } });
        row("silent waterblock", Mode::Silent, FanGroup::Waterblock,
            { { 20, 0 }, { 49, 0 }, { 50, 20 }, { 60, 30 }, { 80, 40 }, { 90, 50 } });
        row("silent pump", Mode::Silent, FanGroup::Pump,
            { { 20, 50 }, { 49, 50 }, { 50, 50 }, { 60, 70 }, { 80, 100 }, { 90, 100 } });
        row("balance radiator", Mode::Balance, FanGroup::Radiator,
            { { 20, 28 }, { 35, 28 }, { 40, 40 }, { 70, 70 }, { 90, 100 }, { 100, 100 } });
        row("balance waterblock", Mode::Balance, FanGroup::Waterblock,
            { { 20, 20 }, { 35, 20 }, { 60, 40 }, { 70, 50 }, { 95, 100 }, { 100, 100 } });
        row("balance pump", Mode::Balance, FanGroup::Pump,
            { { 20, 50 }, { 35, 50 }, { 40, 70 }, { 70, 100 }, { 90, 100 } });
        row("game radiator", Mode::Game, FanGroup::Radiator,
            { { 20, 28 }, { 35, 28 }, { 40, 50 }, { 50, 70 }, { 70, 100 }, { 100, 100 } });
        row("game waterblock", Mode::Game, FanGroup::Waterblock,
            { { 20, 20 }, { 35, 20 }, { 40, 40 }, { 70, 70 }, { 90, 100 }, { 100, 100 } });
        row("game pump", Mode::Game, FanGroup::Pump,
            { { 20, 70 }, { 35, 70 }, { 40, 100 }, { 50, 100 }, { 60, 100 }, { 100, 100 } });
    }

    void shownCurvesGoThroughThePointsInThePictures()
    {
        QFETCH(Mode, mode);
        QFETCH(FanGroup, group);
        QFETCH(QList<QPoint>, points);
        const Curve curve = builtinCurves(mode)->of(group);
        for (const QPoint &point : points)
            QCOMPARE(dutyAt(curve, point.x()), double(point.y()));
    }

    void copyIsAllowed_data() { addModesWithCurves(); }

    void copyIsAllowed()
    {
        QFETCH(Mode, mode);
        QCOMPARE(validateCurves(*customCurvesLike(mode)), QString());
    }

    void copyNeverCoolsLess_data() { addModesWithCurves(); }

    void copyNeverCoolsLess()
    {
        QFETCH(Mode, mode);
        const FanCurves shown = *builtinCurves(mode);
        const FanCurves copy = *customCurvesLike(mode);
        for (FanGroup group : kGroups) {
            for (int tenth = 0; tenth <= 1000; ++tenth) {
                const double temperature = tenth / 10.0;
                const double before = dutyAt(shown.of(group), temperature);
                const double after = dutyAt(copy.of(group), temperature);
                QVERIFY2(after >= before - 1e-9,
                    qPrintable(QStringLiteral("%1 at %2 °C: %3 instead of %4")
                            .arg(groupName(group))
                            .arg(temperature)
                            .arg(after)
                            .arg(before)));
            }
        }
    }

    void copyIsRaisedOnlyWhereTheLimitsAskForIt()
    {
        const auto near = [](const Curve &curve, double temperature, double duty) {
            return std::abs(dutyAt(curve, temperature) - duty) < 1;
        };
        const FanCurves silent = *customCurvesLike(Mode::Silent);
        QVERIFY(near(silent.radiator, 30, 20)); // A stopped fan isn't allowed
        QVERIFY(near(silent.radiator, 55, 31.5));
        QVERIFY(near(silent.radiator, 80, 50));
        QVERIFY(near(silent.radiator, 85, 100));
        QVERIFY(near(silent.pump, 50, 60));
        QVERIFY(near(silent.pump, 80, 100));
        const FanCurves balance = *customCurvesLike(Mode::Balance);
        QVERIFY(near(balance.radiator, 70, 70));
        QVERIFY(near(balance.waterblock, 70, 50));
        QVERIFY(near(balance.pump, 35, 60));
        const FanCurves game = *customCurvesLike(Mode::Game);
        QVERIFY(near(game.radiator, 60, 85));
        QVERIFY(near(game.waterblock, 70, 70));
        QVERIFY(near(game.pump, 20, 70));
    }
};

QTEST_GUILESS_MAIN(TestBuiltinCurves)
#include "tst_builtincurves.moc"

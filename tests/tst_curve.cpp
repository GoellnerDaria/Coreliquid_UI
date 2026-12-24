#include "core/Curve.h"

#include <QRandomGenerator>
#include <QTest>

#include <algorithm>
#include <limits>
#include <numeric>

using namespace coreliquid;

namespace {

constexpr FanGroup kGroups[] = { FanGroup::Radiator, FanGroup::Waterblock, FanGroup::Pump };

/// Any curve the daemon takes, each as likely as the next.
Curve randomCurve(QRandomGenerator &random, FanGroup group)
{
    std::array<int, 86> degrees; // 0 to 85 °C
    std::iota(degrees.begin(), degrees.end(), 0);
    std::shuffle(degrees.begin(), degrees.end(), random);
    std::sort(degrees.begin(), degrees.begin() + kCurvePoints);
    Curve curve;
    for (int i = 0; i < kCurvePoints; ++i)
        curve[i] = { degrees[i], random.bounded(group == FanGroup::Pump ? 60 : 20, 101) };
    curve.back().duty = 100;
    return curve;
}

/// Mostly around the chart, sometimes far outside.
int randomValue(QRandomGenerator &random)
{
    constexpr int kExtremes[] = { std::numeric_limits<int>::min(), std::numeric_limits<int>::max(),
        -1, 0, 85, 86, 100, 101 };
    return random.bounded(4) == 0 ? kExtremes[random.bounded(8)] : random.bounded(-20, 121);
}

} // namespace

class TestCurve : public QObject {
    Q_OBJECT

private slots:
    void defaultsAreValid()
    {
        QVERIFY2(validateCurves(defaultFanCurves()).isEmpty(),
            qPrintable(validateCurves(defaultFanCurves())));
    }

    void pumpFloorIsEnforced()
    {
        Curve curve = defaultFanCurves().pump;
        curve[0].duty = 59;
        QVERIFY(!validateCurve(curve, FanGroup::Pump).isEmpty());
        curve[0].duty = 60;
        QVERIFY(validateCurve(curve, FanGroup::Pump).isEmpty());
    }

    void fanFloorIsLowerThanPumpFloor()
    {
        Curve curve = defaultFanCurves().radiator;
        curve[0].duty = 20;
        QVERIFY(validateCurve(curve, FanGroup::Radiator).isEmpty());
        curve[0].duty = 19;
        QVERIFY(!validateCurve(curve, FanGroup::Radiator).isEmpty());
    }

    void temperaturesMustAscend()
    {
        Curve curve = defaultFanCurves().radiator;
        curve[3].temperature = curve[2].temperature;
        QVERIFY(!validateCurve(curve, FanGroup::Radiator).isEmpty());
    }

    void lastPointMustBeFullSpeedInTime()
    {
        Curve curve = defaultFanCurves().radiator;
        curve[6].duty = 99;
        QVERIFY(!validateCurve(curve, FanGroup::Radiator).isEmpty());
        curve[6].duty = 100;
        curve[6].temperature = 86;
        QVERIFY(!validateCurve(curve, FanGroup::Radiator).isEmpty());
        curve[6].temperature = 85;
        QVERIFY(validateCurve(curve, FanGroup::Radiator).isEmpty());
    }

    void movedPointStaysBetweenItsNeighbours()
    {
        const Curve curve = defaultFanCurves().radiator; // 30, 40, 50, 60, 70, 75 and 80 °C
        QCOMPARE(movePoint(curve, 2, { 55, 70 }, FanGroup::Radiator)[2], CurvePoint({ 55, 70 }));
        QCOMPARE(movePoint(curve, 2, { 200, 45 }, FanGroup::Radiator)[2], CurvePoint({ 59, 45 }));
        QCOMPARE(movePoint(curve, 2, { -5, 45 }, FanGroup::Radiator)[2], CurvePoint({ 41, 45 }));
        QCOMPARE(movePoint(curve, 0, { -5, 45 }, FanGroup::Radiator)[0], CurvePoint({ 0, 45 }));
    }

    void movedPointKeepsToTheSpeedLimits()
    {
        const FanCurves curves = defaultFanCurves();
        QCOMPARE(movePoint(curves.pump, 1, { 40, 0 }, FanGroup::Pump)[1], CurvePoint({ 40, 60 }));
        QCOMPARE(movePoint(curves.waterblock, 1, { 40, 0 }, FanGroup::Waterblock)[1],
            CurvePoint({ 40, 20 }));
        QCOMPARE(
            movePoint(curves.pump, 1, { 40, 150 }, FanGroup::Pump)[1], CurvePoint({ 40, 100 }));
    }

    void speedMayFallWithTemperature()
    {
        const Curve curve = movePoint(defaultFanCurves().pump, 0, { 30, 95 }, FanGroup::Pump);
        QCOMPARE(curve[0].duty, 95);
        QCOMPARE(curve[1].duty, 70);
        QVERIFY(validateCurve(curve, FanGroup::Pump).isEmpty());
    }

    void lastPointMovesOnlyInTemperature()
    {
        const Curve curve = defaultFanCurves().pump;
        QCOMPARE(movePoint(curve, 6, { 100, 40 }, FanGroup::Pump)[6], CurvePoint({ 85, 100 }));
        QCOMPARE(movePoint(curve, 6, { 0, 40 }, FanGroup::Pump)[6], CurvePoint({ 76, 100 }));
    }

    void noMoveEverBreaksACurve()
    {
        QRandomGenerator random(12);
        for (int round = 0; round < 3000; ++round) {
            const FanGroup group = kGroups[round % 3];
            Curve curve = randomCurve(random, group);
            QCOMPARE(validateCurve(curve, group), QString());
            for (int move = 0; move < 30; ++move) {
                const int index = random.bounded(kCurvePoints);
                const CurvePoint to { randomValue(random), randomValue(random) };
                const Curve before = curve;
                curve = movePoint(curve, index, to, group);

                const QString what = QStringLiteral("%1, point %2 to %3:%4")
                                         .arg(serializeCurve(before))
                                         .arg(index)
                                         .arg(to.temperature)
                                         .arg(to.duty);
                QVERIFY2(validateCurve(curve, group).isEmpty(), qPrintable(what));
                for (int other = 0; other < kCurvePoints; ++other)
                    QVERIFY2(other == index || curve[other] == before[other], qPrintable(what));
                // Whatever would be valid is taken as it is
                Curve wanted = before;
                wanted[index] = to;
                if (validateCurve(wanted, group).isEmpty())
                    QVERIFY2(curve == wanted, qPrintable(what));
            }
        }
    }

    void everyCurveCanBeReachedFromAnyOther()
    {
        QRandomGenerator random(34);
        for (int round = 0; round < 3000; ++round) {
            const FanGroup group = kGroups[round % 3];
            // The tightest ones are at either end, a degree between the points
            Curve curve = randomCurve(random, group);
            if (round % 5 == 0) {
                for (int i = 0; i < kCurvePoints; ++i)
                    curve[i].temperature = round % 2 ? i : 79 + i;
            }
            const Curve target = randomCurve(random, group);
            // One pass can leave a point waiting for the next to make room
            for (int pass = 0; pass < kCurvePoints; ++pass) {
                for (int i = 0; i < kCurvePoints; ++i)
                    curve = movePoint(curve, i, target[i], group);
            }
            QCOMPARE(serializeCurve(curve), serializeCurve(target));
        }
    }

    void limitsAreWhatAMoveAllows()
    {
        const FanCurves curves = defaultFanCurves();
        QCOMPARE(
            pointLimits(curves.pump, 0, FanGroup::Pump), PointLimits({ { 0, 60 }, { 39, 100 } }));
        QCOMPARE(pointLimits(curves.radiator, 3, FanGroup::Radiator),
            PointLimits({ { 51, 20 }, { 69, 100 } }));
        QCOMPARE(pointLimits(curves.radiator, 6, FanGroup::Radiator),
            PointLimits({ { 76, 100 }, { 85, 100 } }));
    }

    void serializationRoundTrips()
    {
        const Curve curve = defaultFanCurves().pump;
        QCOMPARE(parseCurve(serializeCurve(curve)), curve);
    }

    void damagedStorageIsRejected()
    {
        QVERIFY(!parseCurve(QStringLiteral("30:60,40")));
        QVERIFY(!parseCurve(QStringLiteral("a:b,1:2,3:4,5:6,7:8,9:10,11:12")));
        QVERIFY(!parseCurve({ }));
    }
};

QTEST_GUILESS_MAIN(TestCurve)
#include "tst_curve.moc"

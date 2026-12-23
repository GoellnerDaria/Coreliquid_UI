#include "core/Curve.h"

#include <QTest>

using namespace coreliquid;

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

    void commandsCoverEveryZoneInOrder()
    {
        FanCurves curves = defaultFanCurves();
        const QStringList commands = curveCommands(curves);
        QCOMPARE(commands.size(), 5);
        const QString radiator = QStringLiteral("30:25 40:35 50:45 60:60 70:75 75:85 80:100");
        QCOMPARE(commands[0], QStringLiteral("CURVE 0 ") + radiator);
        QCOMPARE(commands[2], QStringLiteral("CURVE 2 ") + radiator);
        QVERIFY(commands[3].startsWith(QLatin1String("CURVE 3 30:30")));
        QVERIFY(commands[4].startsWith(QLatin1String("CURVE 4 30:60")));
    }

    void commandFitsTheDaemonsBuffer()
    {
        Curve curve;
        for (int i = 0; i < kCurvePoints; ++i)
            curve[i] = { 100, 100 };
        FanCurves curves { curve, curve, curve };
        QVERIFY(curveCommands(curves)[4].size() < 255);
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

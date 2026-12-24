// How readings are written, above all the ones that aren't there.

#include "core/Readings.h"

#include <QTest>

using namespace coreliquid;

class TestReadings : public QObject {
    Q_OBJECT

private slots:
    void readingsCarryTheirUnit()
    {
        DriverStatus status;
        status.temperature = 47;
        status.speeds = FanSpeeds { 2521, 890, 0, 0, 1327 };
        const Readings readings = describeReadings(status);
        QCOMPARE(readings.temperature, QStringLiteral("47 °C"));
        QCOMPARE(readings.pump, QStringLiteral("2521 rpm"));
        QCOMPARE(readings.waterblock, QStringLiteral("1327 rpm"));
    }

    void missingReadingsAreDashes()
    {
        const auto dash = QStringLiteral("—");
        for (const std::optional<DriverStatus> &status :
            { std::optional<DriverStatus>(), std::optional(DriverStatus()) }) {
            const Readings readings = describeReadings(status);
            QCOMPARE(readings.temperature, dash);
            QCOMPARE(readings.pump, dash);
            QCOMPARE(readings.radiator, dash);
            QCOMPARE(readings.waterblock, dash);
        }
    }

    void stoppedPumpIsAReading()
    {
        DriverStatus status;
        status.speeds = FanSpeeds { 0, 890, 0, 0, 1327 };
        QCOMPARE(describeReadings(status).pump, QStringLiteral("0 rpm"));
    }

    void radiatorShowsWhatTheCoolerReports_data()
    {
        QTest::addColumn<int>("fan1");
        QTest::addColumn<int>("fan2");
        QTest::addColumn<int>("fan3");
        QTest::addColumn<QString>("text");
        QTest::newRow("one for all") << 890 << 0 << 0 << "890 rpm";
        QTest::newRow("all three") << 1180 << 1176 << 1181 << "1180 / 1176 / 1181 rpm";
        // The S360 answers 0 for fans it doesn't report, so 0 can't mean stopped there
        QTest::newRow("third not reported") << 1180 << 1176 << 0 << "1180 / 1176 / — rpm";
        QTest::newRow("second not reported") << 1180 << 0 << 1181 << "1180 / — / 1181 rpm";
        // but it does report the first
        QTest::newRow("standing still") << 0 << 0 << 0 << "0 rpm";
        QTest::newRow("first stopped") << 0 << 1176 << 1181 << "0 / 1176 / 1181 rpm";
    }

    void radiatorShowsWhatTheCoolerReports()
    {
        QFETCH(int, fan1);
        QFETCH(int, fan2);
        QFETCH(int, fan3);
        DriverStatus status;
        status.speeds = FanSpeeds { 2521, fan1, fan2, fan3, 1327 };
        QTEST(describeReadings(status).radiator, "text");
    }
};

QTEST_GUILESS_MAIN(TestReadings)
#include "tst_readings.moc"

// Pattern for unit tests: link coreliquid_core + Qt6::Test, register with
// add_test() in tests/CMakeLists.txt, run with `./build.sh --test`.

#include "core/Protocol.h"

#include <QTest>

using namespace coreliquid;

class TestProtocol : public QObject {
    Q_OBJECT

private slots:
    void customizeIsNotSettable()
    {
        QVERIFY(!isSettable(Mode::Customize));
        QVERIFY(!settableModes().contains(Mode::Customize));
    }

    void everyOtherModeIsSettable()
    {
        for (Mode mode : { Mode::Silent, Mode::Balance, Mode::Game, Mode::Default, Mode::Smart })
            QVERIFY(isSettable(mode));
    }

    void commandUsesCanonicalWireForm()
    {
        QCOMPARE(modeCommand(Mode::Smart), QStringLiteral("MODE 5"));
        QCOMPARE(modeCommand(Mode::Silent), QStringLiteral("MODE 0"));
    }

    void profileCommandFitsTheDaemonsLimit()
    {
        Curve widest;
        for (CurvePoint &point : widest)
            point = { 100, 100 };
        const QString command
            = profileCommand(QString(36, QLatin1Char('x')), { widest, widest, widest });
        QVERIFY(command.size() + 1 <= 255); // with its newline
    }

    void unsavedIsOnlyReadFromASuccessfulAnswer()
    {
        QVERIFY(isUnsaved(QStringLiteral("OK saved=0")));
        QVERIFY(!isUnsaved(QStringLiteral("OK")));
        QVERIFY(!isUnsaved(QStringLiteral("OK saved=1")));
        QVERIFY(!isUnsaved(QStringLiteral("ERR saved=0")));
    }

    void statusParsesKnownFields()
    {
        const auto status = parseStatus(QStringLiteral("OK mode=5 temp=42"));
        QVERIFY(status);
        QCOMPARE(status->mode, Mode::Smart);
        QCOMPARE(status->temperature, 42);
        QVERIFY(!status->speeds);
    }

    void statusTellsWhetherTheCoolerIsConnected()
    {
        QVERIFY(!parseStatus(QStringLiteral("OK mode=5 temp=42 aio=0"))->coolerConnected);
        QVERIFY(parseStatus(QStringLiteral("OK mode=5 temp=42 aio=1"))->coolerConnected);
        // Daemons without the field only ran with a cooler
        QVERIFY(parseStatus(QStringLiteral("OK mode=5 temp=42"))->coolerConnected);
    }

    void statusSaysWhetherTheSensorWorks()
    {
        const auto failed = parseStatus(QStringLiteral("OK mode=5 temp=0 aio=1 sensor=0"));
        QVERIFY(!failed->sensorWorking);
        QVERIFY(!failed->temperature);
        QVERIFY(parseStatus(QStringLiteral("OK mode=5 temp=42 aio=1 sensor=1"))->sensorWorking);
        // Daemons without the field exited without a sensor
        QVERIFY(parseStatus(QStringLiteral("OK mode=5 temp=42 aio=1"))->sensorWorking);
    }

    void statusTreatsZeroAsNoReading()
    {
        QVERIFY(!parseStatus(QStringLiteral("OK mode=2 temp=0"))->temperature);
    }

    void statusToleratesAddedAndReorderedFields()
    {
        const auto status = parseStatus(
            QStringLiteral("OK future=9 temp=50 mode=1 pump=1694 fan1=1 fan2=2 fan3=3 wbfan=589"));
        QVERIFY(status);
        QCOMPARE(status->mode, Mode::Balance);
        QVERIFY(status->speeds);
        QCOMPARE(status->speeds->pump, 1694);
        QCOMPARE(status->speeds->waterblock, 589);
    }

    void statusDoesNotConfuseSimilarKeys()
    {
        const auto status = parseStatus(QStringLiteral("OK submode=4 mode=1 temp=30"));
        QVERIFY(status);
        QCOMPARE(status->mode, Mode::Balance);
    }

    void statusRejectsBadAnswers()
    {
        QVERIFY(!parseStatus(QStringLiteral("ERR nope")));
        QVERIFY(!parseStatus(QStringLiteral("OK temp=30")));
        QVERIFY(!parseStatus(QStringLiteral("OK mode=9 temp=30")));
    }

    void capsFromOldDaemonMeansVersionOne()
    {
        const DriverCaps caps = parseCaps(QStringLiteral("ERR unknown command"));
        QCOMPARE(caps.version, 1);
        QCOMPARE(caps.modes, settableModes());
        QVERIFY(!caps.curves);
        QVERIFY(caps.isOutdated());
    }

    void capsBelowVersionFourOrGarbledAreOutdated()
    {
        QVERIFY(parseCaps(QStringLiteral("OK version=3 modes=0,1,2,4,5 curves=1")).isOutdated());
        QVERIFY(parseCaps(QStringLiteral("OK vers")).isOutdated());
        QVERIFY(parseCaps(QStringLiteral("OK version=four")).isOutdated());
        QVERIFY(parseCaps(QString()).isOutdated());
        QVERIFY(!parseCaps(QStringLiteral("OK version=4")).isOutdated());
        QVERIFY(!parseCaps(QStringLiteral("OK version=5")).isOutdated());
    }

    void profileIdsFollowTheDaemonsRules()
    {
        QVERIFY(isValidProfileId(QStringLiteral("3f2b8c1e-9d4a-4f6b-8e7c-0123456789ab")));
        QVERIFY(isValidProfileId(QStringLiteral("quiet_1")));
        QVERIFY(!isValidProfileId(QString()));
        QVERIFY(!isValidProfileId(QString(37, QLatin1Char('x'))));
        QVERIFY(!isValidProfileId(QStringLiteral("builtin:5")));
        QVERIFY(!isValidProfileId(QStringLiteral("a\n")));
    }

    void statusCarriesTheProfileOnlyInCustomMode()
    {
        QCOMPARE(parseStatus(QStringLiteral("OK mode=3 temp=42 profile=night pump=1"))->profileId,
            QStringLiteral("night"));
        QVERIFY(
            parseStatus(QStringLiteral("OK mode=5 temp=42 profile=night"))->profileId.isEmpty());
        QVERIFY(parseStatus(QStringLiteral("OK mode=3 temp=42"))->profileId.isEmpty());
        // Would otherwise be taken for the UI's own name for Smart
        QVERIFY(parseStatus(QStringLiteral("OK mode=3 temp=42 profile=builtin:5"))
                ->profileId.isEmpty());
    }

    void storedProfileIsReadBack()
    {
        const auto profile = parseStoredProfile(
            QStringLiteral("OK id=night radiator=30:25,40:35,50:45,60:60,70:75,75:85,80:100"
                           " waterblock=30:30,40:40,50:50,60:60,70:75,75:85,80:100"
                           " pump=30:60,40:70,50:75,60:85,70:100,75:100,80:100"));
        QVERIFY(profile);
        QCOMPARE(profile->id, QStringLiteral("night"));
        QCOMPARE(profile->curves, defaultFanCurves());
    }

    void incompleteStoredProfileIsRefused()
    {
        QVERIFY(!parseStoredProfile(QStringLiteral("ERR no profile configured")));
        QVERIFY(!parseStoredProfile(
            QStringLiteral("OK id=night radiator=30:25,40:35,50:45,60:60,70:75,75:85,80:100")));
    }

    void capsParsesFlagsAndModes()
    {
        const DriverCaps caps
            = parseCaps(QStringLiteral("OK version=4 modes=0,1,2,4,5 persist=1 curves=1 rpm=0"));
        QCOMPARE(caps.version, 4);
        QCOMPARE(caps.modes, settableModes());
        QVERIFY(caps.curves);
        QVERIFY(!caps.rpm);
    }

    void socketPathHonoursEnvironment()
    {
        qputenv(kSocketPathEnvVar, "/tmp/coreliquid-mock.sock");
        QCOMPARE(socketPath(), QStringLiteral("/tmp/coreliquid-mock.sock"));
        qunsetenv(kSocketPathEnvVar);
        QCOMPARE(socketPath(), QString::fromLatin1(kDefaultSocketPath));
    }
};

QTEST_GUILESS_MAIN(TestProtocol)
#include "tst_protocol.moc"

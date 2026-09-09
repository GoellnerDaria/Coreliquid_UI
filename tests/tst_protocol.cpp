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
        for (Mode mode : {Mode::Silent, Mode::Balance, Mode::Game, Mode::Default, Mode::Smart})
            QVERIFY(isSettable(mode));
    }

    void commandUsesCanonicalWireForm()
    {
        QCOMPARE(modeCommand(Mode::Smart), QStringLiteral("MODE 5"));
        QCOMPARE(modeCommand(Mode::Silent), QStringLiteral("MODE 0"));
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

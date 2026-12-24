#include "core/Diagnostics.h"

#include <QTest>

using namespace coreliquid;

Q_DECLARE_METATYPE(coreliquid::TransportError)
Q_DECLARE_METATYPE(coreliquid::GroupState)
Q_DECLARE_METATYPE(coreliquid::UnitState)
Q_DECLARE_METATYPE(coreliquid::Health)

class TestDiagnostics : public QObject {
    Q_OBJECT

private slots:
    void groupStates()
    {
        QCOMPARE(classifyGroup(false, false, false), GroupState::Missing);
        QCOMPARE(classifyGroup(true, true, true), GroupState::Member);
        QCOMPARE(classifyGroup(true, false, false), GroupState::NotMember);
        // usermod ran, but this session started before it
        QCOMPARE(classifyGroup(true, false, true), GroupState::NeedsRelogin);
    }

    void failures_data()
    {
        QTest::addColumn<TransportError>("error");
        QTest::addColumn<GroupState>("group");
        QTest::addColumn<UnitState>("unit");
        QTest::addColumn<Health>("expected");

        const auto member = GroupState::Member;
        const auto active = UnitState::Active;
        QTest::newRow("stopped") << TransportError::NotFound << member << UnitState::Inactive
                                 << Health::NotRunning;
        QTest::newRow("unknown unit")
            << TransportError::NotFound << member << UnitState::Unknown << Health::NotRunning;
        QTest::newRow("failed") << TransportError::NotFound << member << UnitState::Failed
                                << Health::ServiceFailed;
        QTest::newRow("not installed") << TransportError::NotFound << member
                                       << UnitState::NotInstalled << Health::NotInstalled;
        QTest::newRow("no group") << TransportError::AccessDenied << GroupState::Missing << active
                                  << Health::GroupMissing;
        QTest::newRow("not member") << TransportError::AccessDenied << GroupState::NotMember
                                    << active << Health::NotInGroup;
        QTest::newRow("relogin") << TransportError::AccessDenied << GroupState::NeedsRelogin
                                 << active << Health::NeedsRelogin;
        QTest::newRow("restricted")
            << TransportError::AccessDenied << member << active << Health::SocketRestricted;
        QTest::newRow("stale") << TransportError::ConnectionRefused << member << active
                               << Health::StaleSocket;
        QTest::newRow("timeout") << TransportError::Timeout << member << active
                                 << Health::NotResponding;
        QTest::newRow("silent") << TransportError::NoAnswer << member << active
                                << Health::ProtocolError;
    }

    void failures()
    {
        QFETCH(TransportError, error);
        QFETCH(GroupState, group);
        QFETCH(UnitState, unit);
        QFETCH(Health, expected);
        QCOMPARE(classifyFailure(error, group, unit), expected);
    }

    void everyProblemExplainsItself()
    {
        for (Health health : { Health::NotInstalled, Health::NotRunning, Health::ServiceFailed,
                 Health::GroupMissing, Health::NotInGroup, Health::NeedsRelogin,
                 Health::SocketRestricted, Health::StaleSocket, Health::NotResponding,
                 Health::ProtocolError, Health::DriverOutdated }) {
            const HealthReport report = describeHealth(health);
            QVERIFY(!report.title.isEmpty());
            QVERIFY(!report.message.isEmpty());
        }
    }

    void aFailedServiceIsNotBlamedOnTheSensor()
    {
        // The daemon keeps running without one
        QVERIFY(!describeHealth(Health::ServiceFailed)
                .message.contains(QStringLiteral("sensor"), Qt::CaseInsensitive));
    }

    void reloginDoesNotSuggestUsermodAgain()
    {
        QVERIFY(describeHealth(Health::NeedsRelogin).fixCommand.isEmpty());
    }

    void onlyServiceProblemsOfferServiceActions()
    {
        QVERIFY(describeHealth(Health::NotRunning).canStart);
        QVERIFY(describeHealth(Health::StaleSocket).canRestart);
        QVERIFY(!describeHealth(Health::NotInGroup).canStart);
        QVERIFY(!describeHealth(Health::NotInGroup).canRestart);
    }
};

QTEST_GUILESS_MAIN(TestDiagnostics)
#include "tst_diagnostics.moc"

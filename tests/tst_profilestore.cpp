#include "core/ProfileStore.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace coreliquid;

class TestProfileStore : public QObject {
    Q_OBJECT

    QString file() const { return m_dir.filePath(QStringLiteral("profiles.ini")); }

    QTemporaryDir m_dir;

private slots:
    void quotedNamesAreCutToFitASentence()
    {
        QCOMPARE(quotedName(QStringLiteral("Night")), QStringLiteral("“Night”"));
        QCOMPARE(quotedName(QString(300, QLatin1Char('W'))),
            QStringLiteral("“") + QString(31, QLatin1Char('W')) + QStringLiteral("…”"));
    }

    void cleanup() { QFile::remove(file()); }

    void builtinsAlwaysExist()
    {
        ProfileStore store(file());
        QCOMPARE(store.profiles().size(), 5);
        QVERIFY(store.profile(builtinProfileId(Mode::Silent)));
        QVERIFY(!store.profile(builtinProfileId(Mode::Customize)));
    }

    void builtinsCannotBeChanged()
    {
        ProfileStore store(file());
        const QString id = builtinProfileId(Mode::Game);
        QVERIFY(!store.rename(id, QStringLiteral("x")));
        QVERIFY(!store.remove(id));
        QVERIFY(!store.updateCurves(id, defaultFanCurves()));
    }

    void customProfilesSurviveReload()
    {
        QString id;
        FanCurves curves = defaultFanCurves();
        curves.pump[0].duty = 72;
        {
            ProfileStore store(file());
            id = store.create(QStringLiteral("Night"), curves);
            QVERIFY(!id.isEmpty());
        }
        ProfileStore reopened(file());
        const auto profile = reopened.profile(id);
        QVERIFY(profile);
        QCOMPARE(profile->name, QStringLiteral("Night"));
        QCOMPARE(*profile->curves, curves);
        QCOMPARE(profile->mode, Mode::Customize);
    }

    void updateRenameDuplicateDelete()
    {
        ProfileStore store(file());
        const QString id = store.create(QStringLiteral("A"), defaultFanCurves());

        QVERIFY(store.rename(id, QStringLiteral("B")));
        QCOMPARE(store.profile(id)->name, QStringLiteral("B"));

        FanCurves changed = defaultFanCurves();
        changed.radiator[0].duty = 44;
        QVERIFY(store.updateCurves(id, changed));
        QCOMPARE(*store.profile(id)->curves, changed);

        const QString copy = store.duplicate(id, QStringLiteral("C"));
        QVERIFY(!copy.isEmpty() && copy != id);
        QCOMPARE(*store.profile(copy)->curves, changed);

        QVERIFY(store.remove(id));
        QVERIFY(!store.profile(id));
        QVERIFY(store.profile(copy));
    }

    void invalidCurvesAreRefused()
    {
        ProfileStore store(file());
        FanCurves bad = defaultFanCurves();
        bad.pump[0].duty = 10;
        QVERIFY(store.create(QStringLiteral("Bad"), bad).isEmpty());

        const QString id = store.create(QStringLiteral("Good"), defaultFanCurves());
        QVERIFY(!store.updateCurves(id, bad));
        QCOMPARE(*store.profile(id)->curves, defaultFanCurves());
    }

    void emptyNamesAreRefused()
    {
        ProfileStore store(file());
        QVERIFY(store.create(QStringLiteral("   "), defaultFanCurves()).isEmpty());
    }

    void profileCanBeAddedUnderAGivenId()
    {
        const QString id = QStringLiteral("from-ctl");
        {
            ProfileStore store(file());
            QVERIFY(store.add(id, QStringLiteral("Night"), defaultFanCurves()));
        }
        const ProfileStore reopened(file());
        QCOMPARE(reopened.profile(id)->name, QStringLiteral("Night"));
        QCOMPARE(*reopened.profile(id)->curves, defaultFanCurves());
    }

    void addRefusesWhatCouldNotBeRecognisedOrApplied()
    {
        ProfileStore store(file());
        const QString name = QStringLiteral("Night");
        QVERIFY(!store.add(QString(), name, defaultFanCurves()));
        QVERIFY(!store.add(builtinProfileId(Mode::Smart), name, defaultFanCurves()));
        QVERIFY(!store.add(QStringLiteral("two words"), name, defaultFanCurves()));
        FanCurves bad = defaultFanCurves();
        bad.pump[0].duty = 10;
        QVERIFY(!store.add(QStringLiteral("a"), name, bad));

        QVERIFY(store.add(QStringLiteral("a"), name, defaultFanCurves()));
        QVERIFY(!store.add(QStringLiteral("a"), QStringLiteral("Again"), defaultFanCurves()));
        QCOMPARE(store.profile(QStringLiteral("a"))->name, name);
    }

    void settingsWithTheOldActiveProfileStillLoad()
    {
        QString id;
        {
            ProfileStore store(file());
            id = store.create(QStringLiteral("Night"), defaultFanCurves());
            QSettings settings(file(), QSettings::IniFormat);
            settings.setValue(QStringLiteral("activeProfile"), id);
        }
        ProfileStore store(file());
        QVERIFY(store.profile(id));
        QVERIFY(store.rename(id, QStringLiteral("Evening")));
        QCOMPARE(ProfileStore(file()).profile(id)->name, QStringLiteral("Evening"));
    }

    void damagedEntriesAreDropped()
    {
        {
            QSettings settings(file(), QSettings::IniFormat);
            settings.beginWriteArray(QStringLiteral("profiles"), 1);
            settings.setArrayIndex(0);
            settings.setValue(QStringLiteral("id"), QStringLiteral("x"));
            settings.setValue(QStringLiteral("name"), QStringLiteral("Unsafe"));
            // Parses, but would run the pump at 10 %
            const QString low = QStringLiteral("30:10,40:10,50:10,60:10,70:10,75:10,80:100");
            settings.setValue(QStringLiteral("radiator"), low);
            settings.setValue(QStringLiteral("waterblock"), low);
            settings.setValue(QStringLiteral("pump"), low);
            settings.endArray();
        }
        ProfileStore store(file());
        QVERIFY(!store.profile(QStringLiteral("x")));
    }
};

QTEST_GUILESS_MAIN(TestProfileStore)
#include "tst_profilestore.moc"

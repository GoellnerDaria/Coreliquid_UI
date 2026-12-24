// Unsaved changes to profiles, and what is on disk meanwhile.

#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

using namespace coreliquid;

namespace {

FanCurves louderCurves()
{
    FanCurves curves = defaultFanCurves();
    curves.radiator[0].duty = 44;
    return curves;
}

} // namespace

class TestDrafts : public QObject {
    Q_OBJECT

    QString file() const { return m_dir.filePath(QStringLiteral("d/profiles.ini")); }

    /// Not through QSettings, which would also show what it couldn't write.
    QByteArray onDisk() const
    {
        QFile saved(file());
        return saved.open(QIODevice::ReadOnly) ? saved.readAll() : QByteArray();
    }

    void setWritable(bool writable) const
    {
        QFile::setPermissions(m_dir.filePath(QStringLiteral("d")),
            writable ? QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                     : QFile::ReadOwner | QFile::ExeOwner);
        QFile::setPermissions(
            file(), writable ? QFile::ReadOwner | QFile::WriteOwner : QFile::ReadOwner);
    }

    QTemporaryDir m_dir;

private slots:
    void init() { QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("d"))); }

    void cleanup()
    {
        setWritable(true);
        QFile::remove(file());
    }

    void editingChangesNothingButTheDraft()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        const QByteArray before = onDisk();
        QVERIFY(!before.isEmpty());
        QCOMPARE(drafts.curves(id), defaultFanCurves());
        QVERIFY(!drafts.has(id));

        QSignalSpy stored(&store, &ProfileStore::changed);
        QSignalSpy marked(&drafts, &ProfileDrafts::idsChanged);
        drafts.edit(id, louderCurves());
        QVERIFY(drafts.has(id));
        QCOMPARE(drafts.ids(), QStringList { id });
        QCOMPARE(drafts.curves(id), louderCurves());
        QCOMPARE(*store.profile(id)->curves, defaultFanCurves());
        QCOMPARE(onDisk(), before);
        QCOMPARE(stored.size(), 0);
        QCOMPARE(marked.size(), 1);

        FanCurves again = louderCurves();
        again.pump[0].duty = 90;
        drafts.edit(id, again);
        QCOMPARE(marked.size(), 1);
    }

    void draftLikeTheSavedVersionIsNone()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        drafts.edit(id, defaultFanCurves());
        QVERIFY(!drafts.has(id));
        drafts.edit(id, louderCurves());
        drafts.edit(id, defaultFanCurves());
        QVERIFY(!drafts.has(id));
        // The saved version can also become like the draft
        drafts.edit(id, louderCurves());
        QVERIFY(store.updateCurves(id, louderCurves()));
        QVERIFY(!drafts.has(id));
    }

    void onlyValidCurvesOfCustomProfilesAreTaken()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        FanCurves bad = defaultFanCurves();
        bad.pump[0].duty = 10;
        drafts.edit(id, bad);
        drafts.edit(builtinProfileId(Mode::Smart), louderCurves());
        drafts.edit(QStringLiteral("unknown"), louderCurves());
        QCOMPARE(drafts.ids(), QStringList());
        QVERIFY(!drafts.curves(builtinProfileId(Mode::Smart)));
    }

    void saveStoresAndDiscardForgets()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString night = store.create(QStringLiteral("Night"), defaultFanCurves());
        const QString day = store.create(QStringLiteral("Day"), defaultFanCurves());
        drafts.edit(night, louderCurves());
        drafts.edit(day, louderCurves());

        drafts.discard(day);
        QCOMPARE(drafts.ids(), QStringList { night });
        QCOMPARE(drafts.curves(day), defaultFanCurves());

        QVERIFY(drafts.save(night));
        QCOMPARE(drafts.ids(), QStringList());
        QCOMPARE(*store.profile(night)->curves, louderCurves());
        QCOMPARE(*store.profile(day)->curves, defaultFanCurves());
        QVERIFY(onDisk().contains("30:44"));
    }

    void draftFollowsItsProfile()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        drafts.edit(id, louderCurves());

        QVERIFY(store.rename(id, QStringLiteral("Evening")));
        QCOMPARE(drafts.curves(id), louderCurves());
        QVERIFY(!onDisk().contains("30:44"));

        // The copy is what the user was looking at, and the original stays unsaved
        const QString copy = drafts.duplicate(id, QStringLiteral("Copy"));
        QCOMPARE(*store.profile(copy)->curves, louderCurves());
        QCOMPARE(drafts.ids(), QStringList { id });
        QVERIFY(drafts.duplicate(builtinProfileId(Mode::Smart), QStringLiteral("x")).isEmpty());

        // Added again under the same ID, it starts without old changes
        QVERIFY(store.remove(id));
        QCOMPARE(drafts.ids(), QStringList());
        QVERIFY(store.add(id, QStringLiteral("Back"), defaultFanCurves()));
        QCOMPARE(drafts.curves(id), defaultFanCurves());
    }

    void failedWriteChangesNothingAndKeepsTheDraft()
    {
        if (geteuid() == 0)
            QSKIP("root can write anywhere");
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        const QByteArray before = onDisk();
        drafts.edit(id, louderCurves());

        QSignalSpy failed(&store, &ProfileStore::writeFailed);
        QSignalSpy changed(&store, &ProfileStore::changed);
        setWritable(false);
        QVERIFY(!drafts.save(id));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().first().toString(), file());
        QCOMPARE(drafts.curves(id), louderCurves());
        QCOMPARE(*store.profile(id)->curves, defaultFanCurves());

        QVERIFY(!store.rename(id, QStringLiteral("Other")));
        QCOMPARE(store.profile(id)->name, QStringLiteral("Night"));
        QVERIFY(!store.remove(id));
        QVERIFY(store.profile(id));
        QVERIFY(store.create(QStringLiteral("New"), defaultFanCurves()).isEmpty());
        QCOMPARE(store.profiles().size(), 6);
        QCOMPARE(changed.size(), 0);
        QCOMPARE(onDisk(), before);

        // What failed must not slip into the file with a later write
        setWritable(true);
        QSettings other(file(), QSettings::IniFormat);
        other.setValue(QStringLiteral("window/x"), 1);
        other.sync();
        QVERIFY(onDisk().contains("Night"));
        QVERIFY(!onDisk().contains("30:44"));
        QVERIFY(!onDisk().contains("New"));

        QVERIFY(drafts.save(id));
        QVERIFY(onDisk().contains("30:44"));
        QVERIFY(!drafts.has(id));
    }

    void writeThatBreaksOffIsAFailedWrite()
    {
        ProfileStore store(file());
        ProfileDrafts drafts(&store);
        const QString id = store.create(QStringLiteral("Night"), defaultFanCurves());
        const QByteArray before = onDisk();
        QVERIFY(before.size() > 200);
        drafts.edit(id, louderCurves());

        // Like a full disk: the file can be opened, but not all of it can be written
        rlimit usual { };
        QCOMPARE(getrlimit(RLIMIT_FSIZE, &usual), 0);
        rlimit small = usual;
        small.rlim_cur = 100;
        const auto handler = signal(SIGXFSZ, SIG_IGN);
        QCOMPARE(setrlimit(RLIMIT_FSIZE, &small), 0);
        const bool saved = drafts.save(id);
        setrlimit(RLIMIT_FSIZE, &usual);
        signal(SIGXFSZ, handler);

        QVERIFY(!saved);
        QVERIFY(drafts.has(id));
        QCOMPARE(onDisk(), before);
    }
};

QTEST_GUILESS_MAIN(TestDrafts)
#include "tst_drafts.moc"

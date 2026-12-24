// The start-at-login entry, in a temporary configuration folder.

#include "core/Autostart.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace coreliquid;

class TestAutostart : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    static QByteArray entry()
    {
        QFile file(autostartFilePath());
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static void append(const QByteArray &line)
    {
        QFile file(autostartFilePath());
        QVERIFY(file.open(QIODevice::Append));
        file.write(line + '\n');
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        qputenv("XDG_CONFIG_HOME", m_dir->path().toLocal8Bit());
        QVERIFY(autostartFilePath().startsWith(m_dir->path()));
    }

    void isOffByDefaultAndStartsInTheTray()
    {
        QVERIFY(!isAutostartEnabled());
        QVERIFY(setAutostartEnabled(true, QStringLiteral("/usr/bin/coreliquid-ui")));
        QVERIFY(isAutostartEnabled());
        QVERIFY(entry().contains("\nExec=\"/usr/bin/coreliquid-ui\" --minimized\n"));
        QVERIFY(setAutostartEnabled(false, QString()));
        QVERIFY(!isAutostartEnabled());
        QVERIFY(setAutostartEnabled(false, QString()));
    }

    void unusualPathsAreQuoted()
    {
        // Twice, as the specification asks: once for the argument, once for any string
        QVERIFY(setAutostartEnabled(true, QStringLiteral(R"(/a b/"c"/$d/`e`/f\g/50%u)")));
        QVERIFY2(entry().contains(R"(Exec="/a b/\\"c\\"/\\$d/\\`e\\`/f\\\\g/50%%u" --minimized)"),
            entry().constData());
    }

    void desktopSettingsCanTurnItOff_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::newRow("any desktop") << QByteArray("Hidden=true");
        QTest::newRow("GNOME") << QByteArray("X-GNOME-Autostart-enabled=false");
    }

    void desktopSettingsCanTurnItOff()
    {
        QFETCH(QByteArray, line);
        QVERIFY(setAutostartEnabled(true, QStringLiteral("/usr/bin/coreliquid-ui")));
        append(line);
        QVERIFY(!isAutostartEnabled());
        QVERIFY(setAutostartEnabled(true, QStringLiteral("/usr/bin/coreliquid-ui")));
        QVERIFY(isAutostartEnabled());
    }
};

QTEST_GUILESS_MAIN(TestAutostart)
#include "tst_autostart.moc"

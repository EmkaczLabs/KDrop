#include "../../src/platform/autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

using namespace KDrop::Platform;

class AutostartTest final : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_configRoot.isValid());
        qputenv("XDG_CONFIG_HOME", m_configRoot.path().toUtf8());
    }

    void init()
    {
        const QString path = Autostart::entryPath();
        QFile::remove(path);
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    }

    void createsAndRemovesOnlyManagedEntry()
    {
        QString error;
        QVERIFY2(Autostart::setEnabled(true, &error), qPrintable(error));

        const QString path = Autostart::entryPath();
        QFile entry(path);
        QVERIFY(entry.open(QIODevice::ReadOnly));
        const QByteArray contents = entry.readAll();
        QVERIFY(contents.contains("X-KDrop-Managed=true"));
        QVERIFY(contents.contains("--background"));
        QVERIFY(contents.contains(QCoreApplication::applicationFilePath().toUtf8()));
        QVERIFY(QFileInfo(path).permissions().testFlag(QFile::ReadOwner));
        QVERIFY(!QFileInfo(path).permissions().testFlag(QFile::ReadGroup));
        QVERIFY(!QFileInfo(path).permissions().testFlag(QFile::ReadOther));

        QVERIFY2(Autostart::setEnabled(false, &error), qPrintable(error));
        QVERIFY(!QFileInfo::exists(path));
    }

    void preservesUnmanagedEntry()
    {
        const QString path = Autostart::entryPath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile entry(path);
        QVERIFY(entry.open(QIODevice::WriteOnly));
        const QByteArray original("[Desktop Entry]\nName=User entry\n");
        QCOMPARE(entry.write(original), original.size());
        entry.close();

        QString error;
        QVERIFY(!Autostart::setEnabled(true, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY2(Autostart::setEnabled(false, &error), qPrintable(error));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QCOMPARE(entry.readAll(), original);
    }

    void refusesSymlinkEntry()
    {
        const QString path = Autostart::entryPath();
        const QString target = m_configRoot.filePath(QStringLiteral("user.desktop"));
        QFile targetFile(target);
        QVERIFY(targetFile.open(QIODevice::WriteOnly));
        QCOMPARE(targetFile.write("user data"), qsizetype(9));
        targetFile.close();
        QVERIFY(QFile::link(target, path));

        QString error;
        QVERIFY(!Autostart::setEnabled(true, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QFileInfo(path).isSymLink());
        QVERIFY(targetFile.open(QIODevice::ReadOnly));
        QCOMPARE(targetFile.readAll(), QByteArray("user data"));
    }

    void refusesSymlinkAutostartDirectory()
    {
        const QString path = Autostart::entryPath();
        const QString directory = QFileInfo(path).absolutePath();
        const QString externalDirectory = m_configRoot.filePath(QStringLiteral("external"));
        QVERIFY(QDir().rmdir(directory));
        QVERIFY(QDir().mkpath(externalDirectory));

        const QString target = externalDirectory + QStringLiteral("/kdrop.desktop");
        QFile targetFile(target);
        QVERIFY(targetFile.open(QIODevice::WriteOnly));
        QCOMPARE(targetFile.write(QByteArray("external entry")), qint64(14));
        targetFile.close();
        QVERIFY(QFile::link(externalDirectory, directory));

        QString error;
        QVERIFY(!Autostart::setEnabled(false, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(targetFile.open(QIODevice::ReadOnly));
        QCOMPARE(targetFile.readAll(), QByteArray("external entry"));
        QVERIFY(QFile::remove(directory));
    }

    void boundsReadsOfExistingAutostartEntries()
    {
        const QString path = Autostart::entryPath();
        QFile entry(path);
        QVERIFY(entry.open(QIODevice::WriteOnly));
        const QByteArray oversized(64 * 1024 + 1, 'x');
        QCOMPARE(entry.write(oversized), qint64(oversized.size()));
        entry.close();

        QString error;
        QVERIFY(!Autostart::setEnabled(true, &error));
        QVERIFY(error.contains(QStringLiteral("supported size")));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QCOMPARE(entry.readAll(), oversized);
    }

private:
    QTemporaryDir m_configRoot;
};

QTEST_GUILESS_MAIN(AutostartTest)
#include "autostart_test.moc"

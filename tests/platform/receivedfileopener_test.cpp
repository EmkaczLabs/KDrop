#include "../../src/platform/receivedfileopener.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class ReceivedFileOpenerTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void acceptsFileBeneathDestination()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString destination = root.filePath(QStringLiteral("received"));
        QVERIFY(QDir().mkpath(destination));
        const QString path = destination + QStringLiteral("/nested/photo.txt");
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("photo");
        file.close();
        QCOMPARE(KDrop::Platform::containedReceivedFilePath(path, destination), QFileInfo(path).canonicalFilePath());
    }

    void rejectsOutsideMissingAndSymlinkFiles()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString destination = root.filePath(QStringLiteral("received"));
        QVERIFY(QDir().mkpath(destination));
        const QString outsidePath = root.filePath(QStringLiteral("outside.txt"));
        QFile outside(outsidePath);
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.write("outside");
        outside.close();

        QVERIFY(KDrop::Platform::containedReceivedFilePath(outsidePath, destination).isEmpty());
        QVERIFY(KDrop::Platform::containedReceivedFilePath(root.filePath(QStringLiteral("missing")), destination).isEmpty());
        const QString link = destination + QStringLiteral("/link.txt");
        QVERIFY(QFile::link(outsidePath, link));
        QVERIFY(KDrop::Platform::containedReceivedFilePath(link, destination).isEmpty());
    }

    void rejectsMissingOrSymlinkDestination()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString outsidePath = root.filePath(QStringLiteral("outside.txt"));
        QFile outside(outsidePath);
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.close();
        QVERIFY(KDrop::Platform::containedReceivedFilePath(outsidePath, root.filePath(QStringLiteral("missing"))).isEmpty());
        const QString realDir = root.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(realDir));
        const QString linkDir = root.filePath(QStringLiteral("linked"));
        QVERIFY(QFile::link(realDir, linkDir));
        QVERIFY(KDrop::Platform::containedReceivedFilePath(outsidePath, linkDir).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ReceivedFileOpenerTest)
#include "receivedfileopener_test.moc"

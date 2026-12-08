#include "../../src/platform/singleinstance.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

class SingleInstanceTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void forwardsActivationToPrimary()
    {
        KDrop::Platform::SingleInstance primary;
        QSignalSpy activation(&primary, &KDrop::Platform::SingleInstance::activationRequested);
        QCOMPARE(primary.startOrForward(), KDrop::Platform::SingleInstance::StartResult::PrimaryInstance);

        QVERIFY(KDrop::Platform::SingleInstance::forward());
        QTRY_COMPARE(activation.count(), 1);
    }

    void forwardsAbsoluteLocalFileUrls()
    {
        KDrop::Platform::SingleInstance primary;
        QSignalSpy opened(&primary, &KDrop::Platform::SingleInstance::openFilesRequested);
        QCOMPARE(primary.startOrForward(), KDrop::Platform::SingleInstance::StartResult::PrimaryInstance);

        const QUrl selected = QUrl::fromLocalFile(QStringLiteral("/tmp/kdrop-selected file.txt"));
        QVERIFY(KDrop::Platform::SingleInstance::forward({selected}));
        QTRY_COMPARE(opened.count(), 1);
        const auto files = qvariant_cast<QList<QUrl>>(opened.takeFirst().at(0));
        QCOMPARE(files.size(), 1);
        QCOMPARE(files.first().toLocalFile(), selected.toLocalFile());
    }

    void rejectsRemoteUrlsAndOversizedLists()
    {
        QVERIFY(!KDrop::Platform::SingleInstance::forward({QUrl(QStringLiteral("https://example.invalid/file"))}));
        QVERIFY(!KDrop::Platform::SingleInstance::forward({QUrl(QStringLiteral("file://example.invalid/file"))}));
        QVERIFY(!KDrop::Platform::SingleInstance::forward({QUrl(QStringLiteral("file:relative/path"))}));
        QList<QUrl> tooMany;
        tooMany.fill(QUrl::fromLocalFile(QStringLiteral("/tmp/file")), 129);
        QVERIFY(!KDrop::Platform::SingleInstance::forward(tooMany));
    }

    void rejectsMalformedTrailingAndOversizedIpcFrames()
    {
        KDrop::Platform::SingleInstance primary;
        QSignalSpy activation(&primary, &KDrop::Platform::SingleInstance::activationRequested);
        QSignalSpy opened(&primary, &KDrop::Platform::SingleInstance::openFilesRequested);
        QCOMPARE(primary.startOrForward(), KDrop::Platform::SingleInstance::StartResult::PrimaryInstance);

        const auto sendRaw = [](const QByteArray &frame) {
            QLocalSocket socket;
            socket.connectToServer(KDrop::Platform::SingleInstance::serverName(), QIODevice::WriteOnly);
            if (!socket.waitForConnected(1000))
                return false;
            if (socket.write(frame) != frame.size())
                return false;
            return socket.waitForBytesWritten(3000);
        };

        QVERIFY(sendRaw(QByteArrayLiteral("{not-json}\n")));
        QTest::qWait(20);
        QVERIFY(sendRaw(QByteArrayLiteral("{\"command\":\"show\"}\nextra")));
        QTest::qWait(20);
        QVERIFY(sendRaw(QByteArray(1024 * 1024 + 1, 'x')));
        QTest::qWait(20);
        QCOMPARE(activation.count(), 0);
        QCOMPARE(opened.count(), 0);
    }

    void endpointUsesAbsolutePrivateRuntimePath()
    {
        const QString endpoint = KDrop::Platform::SingleInstance::serverName();
        QVERIFY(QFileInfo(endpoint).isAbsolute());
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        QVERIFY(!runtime.isEmpty());
        QVERIFY(endpoint.startsWith(QDir::cleanPath(runtime) + QDir::separator()));
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    SingleInstanceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "singleinstance_test.moc"

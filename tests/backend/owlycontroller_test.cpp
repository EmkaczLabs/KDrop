#include "../../src/backend/owlycontroller.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

class OwlyControllerTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KDropTests"));
        QCoreApplication::setApplicationName(QStringLiteral("OwlyControllerTest"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    }

    void init()
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void destinationAndVisibilityPreferencesPersist()
    {
        const QString defaultDestination = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads/AirDrop"));
        {
            OwlyController controller;
            QCOMPARE(controller.destination(), defaultDestination);
            QCOMPARE(controller.visibilityDurationSeconds(), 600);
            controller.setDestination(QStringLiteral("/tmp/KDrop/受信"));
            controller.setVisibilityDurationSeconds(1800);
        }

        OwlyController reloaded;
        QCOMPARE(reloaded.destination(), QStringLiteral("/tmp/KDrop/受信"));
        QCOMPARE(reloaded.visibilityDurationSeconds(), 1800);
        reloaded.setVisibilityDurationSeconds(42);
        QCOMPARE(reloaded.visibilityDurationSeconds(), 1800);
    }

    void phaseTwoPreferencesPersistValidateAndReset()
    {
        const QString defaultDestination = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads/AirDrop"));
        {
            OwlyController controller;
            controller.setNotificationsEnabled(false);
            controller.setMinimizeToTray(false);
            controller.setAutostartEnabled(true);
            controller.setDisplayName(QString::fromUtf8("Büro Mac 🖥️"));
            controller.setHistoryRetention(17);

            QCOMPARE(controller.displayName(), QString::fromUtf8("Büro Mac 🖥️"));
            QCOMPARE(controller.helperProcessEnvironment().value(QStringLiteral("KDROP_DEVICE_NAME")),
                     controller.displayName());
            QCOMPARE(controller.historyRetention(), 17);
            controller.setHistoryRetention(0);
            controller.setHistoryRetention(101);
            controller.setDisplayName(QStringLiteral("   "));
            controller.setDisplayName(QString(129, QLatin1Char('x')));
            controller.setDisplayName(QStringLiteral("bad\nname"));
            QCOMPARE(controller.historyRetention(), 17);
            QCOMPARE(controller.displayName(), QString::fromUtf8("Büro Mac 🖥️"));
        }

        {
            OwlyController reloaded;
            QVERIFY(!reloaded.notificationsEnabled());
            QVERIFY(!reloaded.minimizeToTray());
            QVERIFY(reloaded.autostartEnabled());
            QCOMPARE(reloaded.displayName(), QString::fromUtf8("Büro Mac 🖥️"));
            QCOMPARE(reloaded.historyRetention(), 17);

            reloaded.resetSettings();
            QCOMPARE(reloaded.destination(), defaultDestination);
            QCOMPARE(reloaded.visibilityDurationSeconds(), 600);
            QVERIFY(reloaded.notificationsEnabled());
            QVERIFY(reloaded.minimizeToTray());
            QVERIFY(!reloaded.autostartEnabled());
            QCOMPARE(reloaded.displayName(), QStringLiteral("KDrop Linux"));
            QCOMPARE(reloaded.historyRetention(), 100);
        }
    }

    void visibilityCountdownUsesFakeBootClockAndStopsAtExpiry()
    {
        qint64 nowMs = 10'000;
        OwlyController controller(true);
        controller.setClockForTesting([&nowMs] { return nowMs; });
        controller.setVisibilityDurationSeconds(600);
        controller.startRadio(QStringLiteral("/tmp/kdrop-mock"));
        QTRY_VERIFY(controller.confirmationRequired());
        controller.confirmRadioStart();
        QTRY_VERIFY(controller.radioActive());
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(600));

        nowMs += 30'001;
        controller.updateVisibilityCountdown();
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(570));

        controller.setVisibilityDurationSeconds(1800);
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(1800));
        nowMs += 1'799'001;
        controller.updateVisibilityCountdown();
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(1));
        QVERIFY(controller.radioActive());

        nowMs += 1'000;
        controller.updateVisibilityCountdown();
        QVERIFY(!controller.radioActive());
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(0));
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
        QVERIFY(controller.m_commands.isEmpty());
    }

    void untilDisabledVisibilityDoesNotExpireOnFakeClockJump()
    {
        qint64 nowMs = 1'000;
        OwlyController controller(true);
        controller.setClockForTesting([&nowMs] { return nowMs; });
        controller.setVisibilityDurationSeconds(0);
        controller.startRadio(QStringLiteral("/tmp/kdrop-mock"));
        QTRY_VERIFY(controller.confirmationRequired());
        controller.confirmRadioStart();
        QTRY_VERIFY(controller.radioActive());

        nowMs += 10LL * 24 * 60 * 60 * 1000;
        controller.updateVisibilityCountdown();
        QVERIFY(controller.radioActive());
        QCOMPARE(controller.visibilityRemainingSeconds(), qint64(0));
        controller.stopRadio();
    }

    void settingsAndHistoryFileArePrivate()
    {
#ifdef Q_OS_UNIX
        OwlyController controller;
        controller.setDestination(QStringLiteral("/tmp/KDrop/受信"));
        controller.addHistoryEntry(QStringLiteral("private-check"), QStringLiteral("incoming"),
                                   QStringLiteral("Sender name"), {QStringLiteral("private-name.txt")},
                                   {QStringLiteral("12")}, QStringLiteral("completed"));

        QSettings settings;
        const QString settingsFile = settings.fileName();
        const QString settingsDirectory = QFileInfo(settingsFile).absolutePath();
#ifdef Q_OS_UNIX
        struct stat directoryStat {};
        struct stat settingsFileStat {};
        const QByteArray encodedDirectory = QFile::encodeName(settingsDirectory);
        const QByteArray encodedSettingsFile = QFile::encodeName(settingsFile);
        QVERIFY(::stat(encodedDirectory.constData(), &directoryStat) == 0);
        QVERIFY(::stat(encodedSettingsFile.constData(), &settingsFileStat) == 0);
        QCOMPARE(directoryStat.st_mode & 0777, mode_t(0700));
        QCOMPARE(settingsFileStat.st_mode & 0777, mode_t(0600));
#endif
#endif
    }

    void refusesSymlinkedSettingsFile()
    {
#ifdef Q_OS_UNIX
        QSettings settings;
        const QString settingsFile = settings.fileName();
        const QString targetFile = QDir(m_settingsDirectory.path()).filePath(QStringLiteral("outside.ini"));
        settings.clear();
        settings.sync();
        QFile::remove(settingsFile);
        QVERIFY(QFile::link(targetFile, settingsFile));

        OwlyController controller;

        QCOMPARE(controller.destination(),
                 QDir(QDir::homePath()).filePath(QStringLiteral("Downloads/AirDrop")));
        QVERIFY(!controller.error().isEmpty());
        QVERIFY(QFileInfo(settingsFile).isSymLink());
        QVERIFY(!QFileInfo::exists(targetFile));
        controller.setDestination(QStringLiteral("/tmp/KDrop/受信"));
        QCOMPARE(controller.destination(), QStringLiteral("/tmp/KDrop/受信"));
        QVERIFY(!controller.error().isEmpty());
        QVERIFY(!QFileInfo::exists(targetFile));
        QFile::remove(settingsFile);
#endif
    }

    void receiveFolderOpenRequestEmitsNoUntrustedPath()
    {
        OwlyController controller;
        QSignalSpy openFolderSpy(&controller, &OwlyController::openReceiveFolderRequested);
        QVERIFY(openFolderSpy.isValid());

        controller.requestOpenReceiveFolder();

        QCOMPARE(openFolderSpy.size(), 1);
        QCOMPARE(openFolderSpy.constFirst().size(), 0);
    }

    void historyPersistsAndMarksActiveRowsInterruptedOnReload()
    {
        const QJsonObject incoming{{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                   {QStringLiteral("transfer_id"), QStringLiteral("31")},
                                   {QStringLiteral("sender"), QJsonObject{
                                        {QStringLiteral("name"), QStringLiteral("iPhone")}}},
                                   {QStringLiteral("files"), QJsonArray{QJsonObject{
                                        {QStringLiteral("name"), QStringLiteral("photo.jpg")},
                                        {QStringLiteral("size"), 4096}}}}};
        {
            OwlyController controller;
            controller.m_backendReady = true;
            controller.handleMessage(incoming);
            QCOMPARE(controller.history().size(), 1);
            const QVariantMap entry = controller.history().constFirst().toMap();
            QCOMPARE(entry.value(QStringLiteral("direction")).toString(), QStringLiteral("incoming"));
            QCOMPARE(entry.value(QStringLiteral("device")).toString(), QStringLiteral("iPhone"));
            QCOMPARE(entry.value(QStringLiteral("files")).toStringList(), QStringList{QStringLiteral("photo.jpg")});
            QCOMPARE(entry.value(QStringLiteral("sizes")).toStringList(), QStringList{QStringLiteral("4096")});
            QVERIFY(QDateTime::fromString(entry.value(QStringLiteral("timestamp")).toString(),
                                          Qt::ISODateWithMs).isValid());
            QCOMPARE(entry.value(QStringLiteral("status")).toString(), QStringLiteral("waiting"));
        }

        OwlyController reloaded;
        QCOMPARE(reloaded.history().size(), 1);
        const QVariantMap entry = reloaded.history().constFirst().toMap();
        QCOMPARE(entry.value(QStringLiteral("transfer_id")).toString(), QStringLiteral("31"));
        QCOMPARE(entry.value(QStringLiteral("status")).toString(), QStringLiteral("interrupted"));
        QVERIFY(!entry.value(QStringLiteral("error")).toString().isEmpty());
    }

    void completedIncomingFilesCanBeOpenedOnlyByExplicitRequest()
    {
        QTemporaryDir receivedDirectory;
        QVERIFY(receivedDirectory.isValid());
        const QString receivedPath = QDir(receivedDirectory.path()).filePath(QStringLiteral("received photo.jpg"));
        QFile receivedFile(receivedPath);
        QVERIFY(receivedFile.open(QIODevice::WriteOnly));
        QCOMPARE(receivedFile.write("photo-bytes"), qint64(11));
        receivedFile.close();

        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("50")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("iPhone")}}},
                                  {QStringLiteral("files"), QJsonArray{QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("photo.jpg")},
                                       {QStringLiteral("size"), 11}}}}});
        const QString historyId = controller.history().constFirst().toMap()
                                      .value(QStringLiteral("history_id")).toString();
        QSignalSpy openSpy(&controller, &OwlyController::openReceivedFileRequested);
        QVERIFY(openSpy.isValid());

        controller.requestOpenReceivedFile(historyId, 0);
        QCOMPARE(openSpy.size(), 0);

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.completed")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("50")},
                                  {QStringLiteral("files"), QJsonArray{receivedPath}}});
        const QVariantMap entry = controller.history().constFirst().toMap();
        QCOMPARE(entry.value(QStringLiteral("status")).toString(), QStringLiteral("completed"));
        QCOMPARE(entry.value(QStringLiteral("files")).toStringList(),
                 QStringList{QStringLiteral("received photo.jpg")});
        QCOMPARE(entry.value(QStringLiteral("sizes")).toStringList(), QStringList{QStringLiteral("11")});
        QCOMPARE(entry.value(QStringLiteral("paths")).toStringList(), QStringList{receivedPath});

        controller.requestOpenReceivedFile(historyId, -1);
        controller.requestOpenReceivedFile(historyId, 1);
        QCOMPARE(openSpy.size(), 0);
        controller.requestOpenReceivedFile(historyId, 0);
        QCOMPARE(openSpy.size(), 1);
        QCOMPARE(openSpy.constFirst().constFirst().toString(), receivedPath);

        controller.removeHistoryEntry(historyId);
        QVERIFY(QFileInfo::exists(receivedPath));

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("51")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("iPhone")}}},
                                  {QStringLiteral("files"), QJsonArray{}}});
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.completed")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("51")},
                                  {QStringLiteral("files"), QJsonArray{receivedPath}}});
        controller.clearHistory();
        QVERIFY(controller.history().isEmpty());
        QVERIFY(QFileInfo::exists(receivedPath));
    }

    void historyIsBoundedToNewestHundredEntries()
    {
        OwlyController controller;
        for (int i = 0; i < 105; ++i) {
            const QString id = QString::number(i);
            controller.addHistoryEntry(id, QStringLiteral("outgoing"), QStringLiteral("Mac"),
                                       {QStringLiteral("file-%1.txt").arg(i)}, {QStringLiteral("10")},
                                       QStringLiteral("completed"));
        }

        QCOMPARE(controller.history().size(), 100);
        QCOMPARE(controller.history().constFirst().toMap().value(QStringLiteral("transfer_id")).toString(),
                 QStringLiteral("104"));
        QCOMPARE(controller.history().constLast().toMap().value(QStringLiteral("transfer_id")).toString(),
                 QStringLiteral("5"));
        QCOMPARE(controller.m_transferHistoryIds.size(), 100);
        QVERIFY(!controller.m_transferHistoryIds.contains(QStringLiteral("4")));
    }

    void historyFieldsAndSerializedPayloadAreBounded()
    {
        OwlyController controller;
        QStringList files;
        QStringList sizes;
        for (int i = 0; i < 35; ++i) {
            files.append(QString(300, QLatin1Char('f')));
            sizes.append(QStringLiteral("12345678901234567890"));
        }
        controller.addHistoryEntry(QStringLiteral("bounded-entry"), QStringLiteral("incoming"),
                                   QString(200, QLatin1Char('d')), files, sizes,
                                   QStringLiteral("transferring"), QString(1000, QLatin1Char('e')));
        controller.addHistoryEntry(QStringLiteral("bounded-entry"), QStringLiteral("incoming"),
                                   QString(200, QLatin1Char('d')), files, sizes,
                                   QStringLiteral("transferring"), QString(1000, QLatin1Char('e')));

        const QVariantMap entry = controller.history().constFirst().toMap();
        QCOMPARE(entry.value(QStringLiteral("device")).toString().size(), 128);
        QVERIFY(entry.value(QStringLiteral("device")).toString().endsWith(QChar(0x2026)));
        QCOMPARE(entry.value(QStringLiteral("error")).toString().size(), 512);
        QVERIFY(entry.value(QStringLiteral("error")).toString().endsWith(QChar(0x2026)));
        QCOMPARE(entry.value(QStringLiteral("files")).toStringList().size(), 30);
        QCOMPARE(entry.value(QStringLiteral("sizes")).toStringList().size(), 30);
        QCOMPARE(entry.value(QStringLiteral("filesOmitted")).toInt(), 5);
        QCOMPARE(entry.value(QStringLiteral("files")).toStringList().constFirst().size(), 256);
        QVERIFY(entry.value(QStringLiteral("files")).toStringList().constFirst().endsWith(QChar(0x2026)));
        QCOMPARE(entry.value(QStringLiteral("sizes")).toStringList().constFirst(),
                 QStringLiteral("12345678901234567890"));

        controller.updateHistoryForTransfer(QStringLiteral("bounded-entry"),
                                            {{QStringLiteral("files"), files},
                                             {QStringLiteral("sizes"), sizes},
                                             {QStringLiteral("status"), QStringLiteral("completed")},
                                             {QStringLiteral("filesOmitted"), 0}});
        QCOMPARE(controller.history().constFirst().toMap().value(QStringLiteral("filesOmitted")).toInt(), 5);

        QStringList largestNames;
        QStringList largestSizes;
        for (int i = 0; i < 30; ++i) {
            largestNames.append(QString(256, QLatin1Char('n')));
            largestSizes.append(QStringLiteral("9876543210"));
        }
        for (int i = 0; i < 100; ++i) {
            controller.addHistoryEntry(QStringLiteral("payload-%1").arg(i), QStringLiteral("outgoing"),
                                       QStringLiteral("Mac"), largestNames, largestSizes,
                                       QStringLiteral("completed"));
        }
        QJsonArray rows;
        for (const QVariant &stored : controller.history())
            rows.append(QJsonObject::fromVariantMap(stored.toMap()));
        QVERIFY(QJsonDocument(rows).toJson(QJsonDocument::Compact).size() <= 512 * 1024);
        QVERIFY(controller.history().size() < 100);
    }

    void largeSizesAndOverlongReceivedPathsAreNotMisrepresented()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("52")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("iPhone")}}},
                                  {QStringLiteral("files"), QJsonArray{QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("large.bin")},
                                       {QStringLiteral("size"), 9007199254740992.0}}}}});

        const QString historyId = controller.history().constFirst().toMap()
                                      .value(QStringLiteral("history_id")).toString();
        QCOMPARE(controller.history().constFirst().toMap().value(QStringLiteral("sizes")).toStringList(),
                 QStringList{QString{}});

        const QString overlongPath(3000, QLatin1Char('p'));
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.completed")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("52")},
                                  {QStringLiteral("files"), QJsonArray{overlongPath}}});
        const QVariantMap entry = controller.history().constFirst().toMap();
        QCOMPARE(entry.value(QStringLiteral("files")).toStringList().constFirst().size(), 256);
        QCOMPARE(entry.value(QStringLiteral("sizes")).toStringList(), QStringList{QString{}});
        QCOMPARE(entry.value(QStringLiteral("paths")).toStringList(), QStringList{QString{}});

        QSignalSpy openSpy(&controller, &OwlyController::openReceivedFileRequested);
        controller.requestOpenReceivedFile(historyId, 0);
        QCOMPARE(openSpy.size(), 0);
    }

    void removingHistoryDoesNotCancelOrRecreateAnActiveTransfer()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("44")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("Mac")}}},
                                  {QStringLiteral("files"), QJsonArray{QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("document.pdf")}}}}});
        const QString historyId = controller.history().constFirst().toMap()
                                      .value(QStringLiteral("history_id")).toString();

        controller.removeHistoryEntry(historyId);

        QCOMPARE(controller.history().size(), 0);
        QCOMPARE(controller.transfers().size(), 1);
        QCOMPARE(controller.transfers().constFirst().toMap().value(QStringLiteral("state")).toString(),
                 QStringLiteral("waiting"));
        QVERIFY(controller.m_commands.isEmpty());

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.response")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("44")},
                                  {QStringLiteral("accepted"), true}});
        QCOMPARE(controller.transfers().constFirst().toMap().value(QStringLiteral("state")).toString(),
                 QStringLiteral("accepted"));
        QCOMPARE(controller.history().size(), 0);
        QVERIFY(controller.m_commands.isEmpty());
    }

    void clearingHistoryDoesNotCancelActiveTransfers()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("45")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("iPhone")}}},
                                  {QStringLiteral("files"), QJsonArray{}}});

        controller.clearHistory();

        QCOMPARE(controller.history().size(), 0);
        QCOMPARE(controller.transfers().size(), 1);
        QCOMPARE(controller.transfers().constFirst().toMap().value(QStringLiteral("state")).toString(),
                 QStringLiteral("waiting"));
        QVERIFY(controller.m_commands.isEmpty());
    }

    void ignoresRepeatedStartWhileOneIsPending()
    {
        OwlyController controller;
        controller.m_radioStarting = true;

        controller.startRadio(QStringLiteral("/tmp/kdrop-test"));

        QVERIFY(controller.m_commands.isEmpty());
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
    }

    void radioStartedUpdatesModeAndClearsPendingState()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.m_radioStarting = true;
        controller.m_pendingStartRequestId = QStringLiteral("start-1");

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("radio.started")},
                                  {QStringLiteral("request_id"), QStringLiteral("start-1")},
                                  {QStringLiteral("radio_owned"), true},
                                  {QStringLiteral("receiver_active"), true},
                                  {QStringLiteral("mdns_registered"), true},
                                  {QStringLiteral("mode"), QStringLiteral("shared")},
                                  {QStringLiteral("destination"), QStringLiteral("/tmp/kdrop-test")}});

        QVERIFY(controller.radioActive());
        QVERIFY(!controller.radioStarting());
        QCOMPARE(controller.radioMode(), QStringLiteral("shared"));
        QCOMPARE(controller.destination(), QStringLiteral("/tmp/kdrop-test"));
    }

    void leaseLossAndRegistrationFailuresCannotLeaveAReadyReceiver()
    {
        OwlyController controller(true);
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("radio.started")},
                                  {QStringLiteral("radio_owned"), true},
                                  {QStringLiteral("receiver_active"), true},
                                  {QStringLiteral("mdns_registered"), false}});
        QVERIFY(!controller.radioActive());
        QVERIFY(!controller.error().isEmpty());

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("radio.started")},
                                  {QStringLiteral("radio_owned"), true},
                                  {QStringLiteral("receiver_active"), true},
                                  {QStringLiteral("mdns_registered"), true}});
        QVERIFY(controller.radioActive());
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("session.ended")},
                                  {QStringLiteral("code"), QStringLiteral("lease_ended")}});
        QVERIFY(!controller.radioActive());
        QVERIFY(controller.error().contains(QStringLiteral("lease")));
        QVERIFY(controller.sessionDiagnostics().contains(QStringLiteral("mDNS registered: no")));
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("session.ended")},
                                  {QStringLiteral("code"), QStringLiteral("release_unconfirmed")},
                                  {QStringLiteral("radio_owned"), true}});
        QVERIFY(controller.radioLeaseOwned());
        QVERIFY(controller.sessionDiagnostics().contains(QStringLiteral("Radio lease held: yes")));
    }

    void newScanClearsExpiredPeersAndReportOmitsPrivateErrorDetails()
    {
        OwlyController controller(true);
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("device.found")},
                                  {QStringLiteral("peer_id"), QStringLiteral("example")},
                                  {QStringLiteral("name"), QStringLiteral("private-device-name")}});
        QVERIFY(!controller.devices().isEmpty());
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("discovery.started")}});
        QVERIFY(!controller.devices().isEmpty());
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("device.lost")},
                                  {QStringLiteral("peer_id"), QStringLiteral("example")}});
        QVERIFY(controller.devices().isEmpty());
        for (int i = 0; i < 30; ++i)
            controller.handleMessage({{QStringLiteral("event"), QStringLiteral("error")},
                                      {QStringLiteral("message"), QStringLiteral("/private/filename")}});
        QCOMPARE(controller.m_sessionEvents.size(), 24);
        QVERIFY(!controller.sessionDiagnostics().contains(QStringLiteral("private")));
    }

    void confirmationAndMatchingErrorReleaseStartGuard()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.m_radioStarting = true;
        controller.m_pendingStartRequestId = QStringLiteral("start-2");

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("radio.confirmation_required")},
                                  {QStringLiteral("request_id"), QStringLiteral("start-2")},
                                  {QStringLiteral("mode"), QStringLiteral("exclusive")}});
        QVERIFY(controller.confirmationRequired());
        QVERIFY(!controller.radioStarting());
        QCOMPARE(controller.radioMode(), QStringLiteral("exclusive"));

        controller.setConfirmationRequired(false);
        controller.m_radioStarting = true;
        controller.m_pendingStartRequestId = QStringLiteral("start-3");
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("error")},
                                  {QStringLiteral("request_id"), QStringLiteral("start-3")},
                                  {QStringLiteral("message"), QStringLiteral("Owly refused the lease")}});
        QVERIFY(!controller.radioStarting());
        QVERIFY(controller.m_pendingStartRequestId.isEmpty());
        QCOMPARE(controller.error(), QStringLiteral("Owly refused the lease"));
    }

    void incomingOfferPreservesUrlsAndSenderModel()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("9007199254740993")},
                                  {QStringLiteral("sender"), QJsonObject{
                                       {QStringLiteral("name"), QStringLiteral("iPhone")},
                                       {QStringLiteral("model"), QStringLiteral("iPhone 17")}}},
                                  {QStringLiteral("files"), QJsonArray{}},
                                  {QStringLiteral("urls"), QJsonArray{QStringLiteral("https://example.test")}},
                                  {QStringLiteral("authorization_timeout_seconds"), 15}});

        QCOMPARE(controller.transfers().size(), 1);
        const QVariantMap transfer = controller.transfers().constFirst().toMap();
        QCOMPARE(transfer.value(QStringLiteral("transfer_id")).toString(), QStringLiteral("9007199254740993"));
        QCOMPARE(transfer.value(QStringLiteral("senderModel")).toString(), QStringLiteral("iPhone 17"));
        QCOMPARE(transfer.value(QStringLiteral("urls")).toStringList(),
                 QStringList{QStringLiteral("https://example.test")});
        QCOMPARE(transfer.value(QStringLiteral("authorizationTimeoutSeconds")).toInt(), 15);
    }

    void unexpectedCleanExitClearsLiveState()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.m_radioActive = true;
        controller.m_radioStarting = true;
        controller.m_confirmationRequired = true;
        controller.m_discovering = true;
        controller.m_radioMode = QStringLiteral("shared");
        controller.m_devices.append(QVariantMap{{QStringLiteral("peer_id"), QStringLiteral("peer-1")}});

        Q_EMIT controller.m_process.finished(0, QProcess::NormalExit);

        QVERIFY(!controller.backendReady());
        QVERIFY(!controller.radioActive());
        QVERIFY(!controller.radioStarting());
        QVERIFY(!controller.confirmationRequired());
        QVERIFY(!controller.discovering());
        QVERIFY(controller.radioMode().isEmpty());
        QVERIFY(controller.devices().isEmpty());
        QCOMPARE(controller.error(), QStringLiteral("The Owly backend stopped unexpectedly."));
    }

    void mockModeDoesNotStartHelperOrPersistMockRecords()
    {
        const QVariantMap persistedRow{{QStringLiteral("history_id"), QStringLiteral("production-row")},
                                       {QStringLiteral("direction"), QStringLiteral("incoming")},
                                       {QStringLiteral("status"), QStringLiteral("completed")}};
        {
            QSettings settings;
            settings.setValue(QStringLiteral("receive/destination"), QStringLiteral("/tmp/production"));
            settings.setValue(QStringLiteral("receive/visibilityDurationSeconds"), 1800);
            settings.setValue(QStringLiteral("transfers/history"), QVariantList{persistedRow});
            settings.sync();
        }

        {
            OwlyController controller(true);
            QVERIFY(controller.mockMode());
            QVERIFY(controller.backendReady());
            QCOMPARE(controller.destination(), QDir(QDir::homePath()).filePath(QStringLiteral("Downloads/AirDrop")));
            QCOMPARE(controller.visibilityDurationSeconds(), 600);
            QVERIFY(controller.history().isEmpty());

            controller.probe();
            controller.setDestination(QStringLiteral("/tmp/mock-destination"));
            controller.setVisibilityDurationSeconds(0);
            controller.addHistoryEntry(QStringLiteral("mock-only"), QStringLiteral("incoming"),
                                       QStringLiteral("Demo Sender"), {QStringLiteral("demo.txt")},
                                       {QStringLiteral("12")}, QStringLiteral("completed"));
            controller.startRadio(QStringLiteral("/tmp/mock-destination"));

            QCOMPARE(controller.history().size(), 1);
            QVERIFY(controller.history().constFirst().toMap().value(QStringLiteral("simulated")).toBool());
            QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
            QVERIFY(controller.m_commands.isEmpty());
            controller.shutdown();
            QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
        }

        QSettings settings;
        QCOMPARE(settings.value(QStringLiteral("receive/destination")).toString(), QStringLiteral("/tmp/production"));
        QCOMPARE(settings.value(QStringLiteral("receive/visibilityDurationSeconds")).toInt(), 1800);
        QCOMPARE(settings.value(QStringLiteral("transfers/history")).toList(), QVariantList{persistedRow});
    }

    void mockRadioRequiresExplicitConfirmationAndStopsInMemory()
    {
        OwlyController controller(true);
        controller.startRadio(QStringLiteral("/tmp/mock"));
        QVERIFY(controller.radioStarting());
        QVERIFY(!controller.radioActive());
        QTRY_VERIFY(controller.confirmationRequired());
        QCOMPARE(controller.radioMode(), QStringLiteral("exclusive"));
        QVERIFY(controller.m_commands.isEmpty());
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);

        controller.confirmRadioStart();
        QTRY_VERIFY(controller.radioActive());
        QCOMPARE(controller.radioMode(), QStringLiteral("mock"));
        QVERIFY(controller.backendReady());

        controller.stopRadio();
        QVERIFY(!controller.radioActive());
        QVERIFY(controller.backendReady());
        QVERIFY(controller.m_commands.isEmpty());
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
    }

    void mockDiscoveryIsDeterministicAndOffersAcceptDeclineAndTimeout()
    {
        OwlyController controller(true);
        controller.startRadio(QStringLiteral("/tmp/mock"));
        QTRY_VERIFY(controller.confirmationRequired());
        controller.confirmRadioStart();
        QTRY_VERIFY(controller.radioActive());

        QSignalSpy offers(&controller, &OwlyController::incomingOffer);
        QVERIFY(offers.isValid());
        controller.discover();
        QVERIFY(controller.discovering());
        QTRY_VERIFY(controller.devices().size() >= 2);
        QVERIFY(controller.devices().constFirst().toMap().value(QStringLiteral("simulated")).toBool());
        QTRY_COMPARE(offers.size(), 1);

        const QString acceptedId = offers.constFirst().constFirst().toString();
        QCOMPARE(controller.transferState(acceptedId), QStringLiteral("waiting"));
        controller.acceptTransfer(acceptedId);
        QCOMPARE(controller.transferState(acceptedId), QStringLiteral("accepted"));
        QTRY_COMPARE(controller.transferState(acceptedId), QStringLiteral("completed"));
        const QVariantList storedHistory = controller.history();
        const auto acceptedHistory = std::find_if(storedHistory.cbegin(), storedHistory.cend(),
                                                  [&acceptedId](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("transfer_id")).toString() == acceptedId;
        });
        QVERIFY(acceptedHistory != storedHistory.cend());
        const QStringList expectedMockFiles{QStringLiteral("demo-photo.jpg"),
                                            QStringLiteral("demo-notes.pdf")};
        QCOMPARE(acceptedHistory->toMap().value(QStringLiteral("files")).toStringList(),
                 expectedMockFiles);
        QVERIFY(acceptedHistory->toMap().value(QStringLiteral("paths")).toStringList()
                    .contains(QString{}));
        QVERIFY(acceptedHistory->toMap().value(QStringLiteral("simulated")).toBool());

        QTRY_VERIFY(!controller.discovering());
        const QVariantList visibleDevices = controller.devices();
        QVERIFY(std::none_of(visibleDevices.cbegin(), visibleDevices.cend(), [](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("peer_id")).toString() == QStringLiteral("mock-peer-mac");
        }));

        controller.discover();
        QTRY_COMPARE(offers.size(), 2);
        const QString declinedId = offers.constLast().constFirst().toString();
        controller.declineTransfer(declinedId);
        QCOMPARE(controller.transferState(declinedId), QStringLiteral("declined"));

        controller.discover();
        QTRY_COMPARE(offers.size(), 3);
        const QString timedOutId = offers.constLast().constFirst().toString();
        QTRY_COMPARE_WITH_TIMEOUT(controller.transferState(timedOutId), QStringLiteral("declinedOrTimedOut"), 5000);
        QVERIFY(controller.m_commands.isEmpty());
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
    }

    void mockOutgoingTransferProgressCompletesCancelsAndFailsWithoutFiles()
    {
        OwlyController controller(true);
        controller.startRadio(QStringLiteral("/tmp/mock"));
        QTRY_VERIFY(controller.confirmationRequired());
        controller.confirmRadioStart();
        QTRY_VERIFY(controller.radioActive());

        QTemporaryDir mockDirectory;
        QVERIFY(mockDirectory.isValid());
        const QString nonexistent = QDir(mockDirectory.path()).filePath(QStringLiteral("kdrop-mock-do-not-create.txt"));
        controller.sendFiles(QStringLiteral("mock-peer-iphone"), {nonexistent});
        QString transferId = controller.transfers().constLast().toMap()
                                 .value(QStringLiteral("transfer_id")).toString();
        QCOMPARE(controller.transferState(transferId), QStringLiteral("sending"));
        QVERIFY(controller.transfers().constLast().toMap().value(QStringLiteral("simulated")).toBool());
        QTRY_VERIFY(controller.transfers().constLast().toMap().value(QStringLiteral("progressAvailable")).toBool());
        QTRY_COMPARE(controller.transferState(transferId), QStringLiteral("completed"));
        QVERIFY(!QFileInfo::exists(nonexistent));

        controller.sendFiles(QStringLiteral("mock-peer-iphone"), {nonexistent});
        transferId = controller.transfers().constLast().toMap().value(QStringLiteral("transfer_id")).toString();
        controller.cancelTransfer(transferId);
        QCOMPARE(controller.transferState(transferId), QStringLiteral("cancelled"));
        QTest::qWait(950);
        QCOMPARE(controller.transferState(transferId), QStringLiteral("cancelled"));
        QVERIFY(!QFileInfo::exists(nonexistent));

        controller.sendFiles(QStringLiteral("mock-peer-failure"), {nonexistent});
        transferId = controller.transfers().constLast().toMap().value(QStringLiteral("transfer_id")).toString();
        QTRY_COMPARE(controller.transferState(transferId), QStringLiteral("failed"));
        QVERIFY(controller.history().constFirst().toMap().value(QStringLiteral("simulated")).toBool());
        QVERIFY(!controller.error().isEmpty());
        QVERIFY(!QFileInfo::exists(nonexistent));
        QVERIFY(controller.m_commands.isEmpty());
        QCOMPARE(controller.m_process.state(), QProcess::NotRunning);
    }

    void discoveryRecoveryAndTransferStages()
    {
        OwlyController controller;
        controller.m_backendReady = true;
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("device.found")},
                                  {QStringLiteral("peer_id"), QStringLiteral("peer-1")},
                                  {QStringLiteral("name"), QStringLiteral("iPhone")}});
        QCOMPARE(controller.devices().size(), 1);

        // Restarting discovery preserves confirmed devices until device.lost arrives.
        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("discovery.started")},
                                  {QStringLiteral("ble_active"), true}});
        QVERIFY(controller.discovering());
        QCOMPARE(controller.devices().size(), 1);

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.started")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("t-stage")},
                                  {QStringLiteral("peer_id"), QStringLiteral("peer-1")}});
        QCOMPARE(controller.transferState(QStringLiteral("t-stage")), QStringLiteral("sending"));

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.stage")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("t-stage")},
                                  {QStringLiteral("stage"), QStringLiteral("reconfirming_receiver")}});
        QCOMPARE(controller.transfers().constFirst().toMap().value(QStringLiteral("stage")).toString(),
                 QStringLiteral("reconfirming_receiver"));

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.accepted")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("t-stage")}});
        QCOMPARE(controller.transferState(QStringLiteral("t-stage")), QStringLiteral("transferring"));
        QCOMPARE(controller.transfers().constFirst().toMap().value(QStringLiteral("stage")).toString(),
                 QStringLiteral("uploading"));

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.declined_or_timed_out")},
                                  {QStringLiteral("transfer_id"), QStringLiteral("t-stage")}});
        QCOMPARE(controller.transferState(QStringLiteral("t-stage")), QStringLiteral("declinedOrTimedOut"));
        QVERIFY(controller.transfers().constFirst().toMap().value(QStringLiteral("stage")).toString().isEmpty());

        controller.handleMessage({{QStringLiteral("event"), QStringLiteral("device.lost")},
                                  {QStringLiteral("peer_id"), QStringLiteral("peer-1")}});
        QCOMPARE(controller.devices().size(), 0);
    }

private:
    QTemporaryDir m_settingsDirectory;
};

QTEST_GUILESS_MAIN(OwlyControllerTest)
#include "owlycontroller_test.moc"

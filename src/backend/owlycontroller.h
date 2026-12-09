#pragma once

#include <QObject>
#include <QJsonObject>
#include <QHash>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQueue>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class OwlyController final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString sessionDiagnostics READ sessionDiagnostics NOTIFY sessionDiagnosticsChanged)
    Q_PROPERTY(bool backendReady READ backendReady NOTIFY backendReadyChanged)
    Q_PROPERTY(bool radioLeaseOwned READ radioLeaseOwned NOTIFY sessionDiagnosticsChanged)
    Q_PROPERTY(bool radioActive READ radioActive NOTIFY radioActiveChanged)
    Q_PROPERTY(bool radioStarting READ radioStarting NOTIFY radioStartingChanged)
    Q_PROPERTY(bool confirmationRequired READ confirmationRequired NOTIFY confirmationRequiredChanged)
    Q_PROPERTY(bool mockMode READ mockMode CONSTANT)
    Q_PROPERTY(bool notificationsEnabled READ notificationsEnabled NOTIFY notificationsEnabledChanged)
    Q_PROPERTY(bool minimizeToTray READ minimizeToTray NOTIFY minimizeToTrayChanged)
    Q_PROPERTY(bool autostartEnabled READ autostartEnabled NOTIFY autostartEnabledChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayNameChanged)
    Q_PROPERTY(bool displayNameSupported READ displayNameSupported CONSTANT)
    Q_PROPERTY(bool discovering READ discovering NOTIFY discoveringChanged)
    Q_PROPERTY(QString radioMode READ radioMode NOTIFY radioModeChanged)
    Q_PROPERTY(QString destination READ destination NOTIFY destinationChanged)
    Q_PROPERTY(int visibilityDurationSeconds READ visibilityDurationSeconds NOTIFY visibilityDurationSecondsChanged)
    Q_PROPERTY(qint64 visibilityRemainingSeconds READ visibilityRemainingSeconds NOTIFY visibilityRemainingSecondsChanged)
    Q_PROPERTY(int historyRetention READ historyRetention NOTIFY historyRetentionChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList transfers READ transfers NOTIFY transfersChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)

public:
    explicit OwlyController(bool mockMode = false, QObject *parent = nullptr);
    ~OwlyController() override;

    QString sessionDiagnostics() const;
    bool backendReady() const { return m_backendReady; }
    bool radioLeaseOwned() const { return m_leaseOwned; }
    bool radioActive() const { return m_radioActive; }
    bool radioStarting() const { return m_radioStarting; }
    bool confirmationRequired() const { return m_confirmationRequired; }
    bool mockMode() const { return m_mockMode; }
    bool notificationsEnabled() const { return m_notificationsEnabled; }
    bool minimizeToTray() const { return m_minimizeToTray; }
    bool autostartEnabled() const { return m_autostartEnabled; }
    QString displayName() const { return m_displayName; }
    bool displayNameSupported() const { return true; }
    bool discovering() const { return m_discovering; }
    QString radioMode() const { return m_radioMode; }
    QString destination() const { return m_destination; }
    int visibilityDurationSeconds() const { return m_visibilityDurationSeconds; }
    qint64 visibilityRemainingSeconds() const;
    int historyRetention() const { return m_historyRetention; }
    QString error() const { return m_error; }
    QVariantList devices() const { return m_devices; }
    QVariantList transfers() const { return m_transfers; }
    QVariantList history() const { return m_history; }

    Q_INVOKABLE void probe();
    Q_INVOKABLE void setDestination(const QString &destination);
    Q_INVOKABLE void setVisibilityDurationSeconds(int seconds);
    Q_INVOKABLE void setNotificationsEnabled(bool enabled);
    Q_INVOKABLE void setMinimizeToTray(bool enabled);
    Q_INVOKABLE void setAutostartEnabled(bool enabled);
    Q_INVOKABLE void setDisplayName(const QString &name);
    Q_INVOKABLE void setHistoryRetention(int count);
    Q_INVOKABLE void resetSettings();
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void removeHistoryEntry(const QString &historyId);
    Q_INVOKABLE void requestOpenReceivedFile(const QString &historyId, int index);
    Q_INVOKABLE void requestRevealReceivedFile(const QString &historyId, int index);
    Q_INVOKABLE void requestOpenReceiveFolder();
    Q_INVOKABLE void startRadio(const QString &destination);
    Q_INVOKABLE void confirmRadioStart();
    Q_INVOKABLE void stopRadio();
    Q_INVOKABLE void discover(int durationSeconds = 15);
    Q_INVOKABLE QString sendFiles(const QString &peerId, const QStringList &files);
    Q_INVOKABLE void acceptTransfer(const QString &transferId);
    Q_INVOKABLE void declineTransfer(const QString &transferId);
    Q_INVOKABLE void cancelTransfer(const QString &transferId);
    Q_INVOKABLE qint64 localFileSize(const QString &path) const;
    Q_INVOKABLE void shutdown();

Q_SIGNALS:
    void sessionDiagnosticsChanged();
    void backendReadyChanged();
    void radioActiveChanged();
    void radioStartingChanged();
    void confirmationRequiredChanged();
    void notificationsEnabledChanged();
    void minimizeToTrayChanged();
    void autostartEnabledChanged();
    void displayNameChanged();
    void discoveringChanged();
    void radioModeChanged();
    void destinationChanged();
    void visibilityDurationSecondsChanged();
    void visibilityRemainingSecondsChanged();
    void historyRetentionChanged();
    void errorChanged();
    void devicesChanged();
    void transfersChanged();
    void historyChanged();
    void openReceivedFileRequested(const QString &path);
    void revealReceivedFileRequested(const QString &path);
    void openReceiveFolderRequested();
    void diagnosticsReceived(const QVariantMap &report);
    void incomingOffer(const QString &transferId, const QString &senderName,
                       const QStringList &fileNames, const QStringList &fileSizes);
    void transferCompleted(const QString &transferId, const QStringList &paths,
                           const QStringList &urls);
    void transferFailed(const QString &transferId, const QString &message);
    void sendRequestStarted(const QString &requestId, const QString &transferId);
    void sendRequestFailed(const QString &requestId, const QString &message);
    void backendEvent(const QVariantMap &event);

private:
    friend class OwlyControllerTest;

    void ensureProcess();
    void loadPersistentState();
    bool persistPreferences();
    void persistHistory();
    void addHistoryEntry(const QString &transferId, const QString &direction,
                         const QString &device, const QStringList &files,
                         const QStringList &sizes, const QString &status,
                         const QString &error = {});
    void updateHistoryForTransfer(const QString &transferId, const QVariantMap &changes);
    bool boundHistory();
    void markActiveTransfersInterrupted();
    void publishHistoryChanged();
    void resetVisibilityDeadline();
    void clearVisibilityDeadline();
    void updateVisibilityCountdown();
    qint64 monotonicNowMilliseconds() const;
    void setClockForTesting(std::function<qint64()> clock);
    QString validatedHistoryFilePath(const QString &historyId, int index) const;
    QString deviceNameForPeer(const QString &peerId) const;
    QString transferState(const QString &transferId) const;
    QProcessEnvironment helperProcessEnvironment() const;
    QString enqueueCommand(QJsonObject command);
    void flushCommands();
    void consumeOutput();
    void handleMessage(const QJsonObject &message);
    void setError(const QString &message);
    void recordSessionEvent(const QString &description);
    void setBackendReady(bool ready);
    void setRadioActive(bool active);
    void setRadioStarting(bool starting);
    void setConfirmationRequired(bool required);
    void setDiscovering(bool discovering);
    void updateTransfer(const QString &id, const QVariantMap &changes);
    void removeTransfer(const QString &id);

    QProcess m_process;
    QTimer m_startupTimer;
    QTimer m_visibilityTimer;
    QElapsedTimer m_fallbackClock;
    QByteArray m_stdoutBuffer;
    QByteArray m_pendingCommandBytes;
    QQueue<QJsonObject> m_commands;
    QVariantList m_devices;
    QVariantList m_transfers;
    QVariantList m_history;
    QHash<QString, QString> m_transferHistoryIds;
    QHash<QString, QVariantMap> m_pendingSendDetails;
    QSet<QString> m_suppressedHistoryTransferIds;
    QString m_radioMode;
    QString m_destination;
    QString m_error;
    QString m_backendVersion;
    QString m_owlyVersion;
    QStringList m_sessionEvents;
    bool m_leaseOwned = false;
    bool m_receiverActive = false;
    bool m_mdnsRegistered = false;
    QString m_pendingStartRequestId;
    int m_visibilityDurationSeconds = 600;
    int m_historyRetention = 100;
    QString m_displayName = QStringLiteral("KDrop Linux");
    qint64 m_visibilityDeadlineMilliseconds = 0;
    qint64 m_lastVisibilityRemainingSeconds = 0;
    std::function<qint64()> m_testClock;
    bool m_backendReady = false;
    bool m_radioActive = false;
    bool m_radioStarting = false;
    bool m_confirmationRequired = false;
    bool m_mockMode = false;
    bool m_notificationsEnabled = true;
    bool m_minimizeToTray = true;
    bool m_autostartEnabled = false;
    bool m_discovering = false;
    bool m_shutdownRequested = false;
    bool m_closeWhenFlushed = false;
    quint64 m_mockDiscoveryGeneration = 0;
    quint64 m_mockStartCounter = 0;
    quint64 m_mockIncomingCounter = 0;
    quint64 m_mockOutgoingCounter = 0;
};

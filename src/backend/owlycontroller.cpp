#include "owlycontroller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBoundaryFinder>
#include <QUuid>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_LINUX
#include <time.h>
#endif

namespace {
constexpr qsizetype MaxMessageBytes = 1024 * 1024;
constexpr int ProtocolVersion = 1;
constexpr int HelperShutdownTimeoutMs = 3000;
constexpr int MaxHistoryEntries = 100;
constexpr int DefaultVisibilityDurationSeconds = 600;
constexpr int MaxHistoryFilesPerEntry = 30;
constexpr int MaxHistoryDeviceCharacters = 128;
constexpr int MaxHistoryErrorCharacters = 512;
constexpr int MaxHistoryFileNameCharacters = 256;
constexpr int MaxHistoryPathCharacters = 2048;
constexpr int MaxHistoryTransferIdCharacters = 128;
constexpr int MaxHistoryTimestampCharacters = 64;
constexpr int MaxHistoryOmittedFileCount = 1000000;
constexpr qsizetype MaxHistorySerializedBytes = 512 * 1024;
constexpr int MinHistoryRetention = 1;
constexpr int MaxHistoryRetention = MaxHistoryEntries;
const QString DestinationSettingKey = QStringLiteral("receive/destination");
const QString VisibilitySettingKey = QStringLiteral("receive/visibilityDurationSeconds");
const QString NotificationsSettingKey = QStringLiteral("preferences/notificationsEnabled");
const QString MinimizeToTraySettingKey = QStringLiteral("preferences/minimizeToTray");
const QString AutostartSettingKey = QStringLiteral("preferences/autostartEnabled");
const QString DisplayNameSettingKey = QStringLiteral("preferences/displayName");
const QString HistoryRetentionSettingKey = QStringLiteral("transfers/historyRetention");
const QString HistorySettingKey = QStringLiteral("transfers/history");

bool validVisibilityDuration(int seconds)
{
    return seconds == 0 || seconds == 600 || seconds == 1800;
}

bool validHistoryRetention(int count)
{
    return count >= MinHistoryRetention && count <= MaxHistoryRetention;
}

QString validatedDisplayName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 128)
        return {};
    for (const QChar character : trimmed) {
        if (character.isNull() || character.category() == QChar::Other_Control)
            return {};
    }
    return trimmed;
}

bool activeTransferStatus(const QString &status)
{
    return status == QStringLiteral("waiting") || status == QStringLiteral("accepted")
        || status == QStringLiteral("sending") || status == QStringLiteral("transferring");
}

QString boundedHistoryText(const QString &value, int maxCharacters)
{
    if (value.size() <= maxCharacters)
        return value;
    if (maxCharacters <= 0)
        return {};
    if (maxCharacters == 1)
        return QString(QChar(0x2026));

    const int limit = maxCharacters - 1;
    QTextBoundaryFinder boundaryFinder(QTextBoundaryFinder::Grapheme, value);
    boundaryFinder.setPosition(limit);
    int boundary = boundaryFinder.isAtBoundary() ? limit : boundaryFinder.toPreviousBoundary();
    if (boundary < 0)
        boundary = 0;
    return value.left(boundary) + QChar(0x2026);
}

QString safeHistorySize(const QString &size)
{
    if (size.isEmpty() || size.size() > 20)
        return {};
    for (const QChar character : size) {
        if (character < QLatin1Char('0') || character > QLatin1Char('9'))
            return {};
    }
    bool ok = false;
    size.toULongLong(&ok, 10);
    return ok ? size : QString{};
}

QString fileSizeString(const QJsonValue &value)
{
    if (value.isString())
        return safeHistorySize(value.toString());
    if (!value.isDouble())
        return {};
    const double size = value.toDouble();
    constexpr double MaxExactlyRepresentableInteger = 9007199254740991.0;
    if (!std::isfinite(size) || size < 0 || size > MaxExactlyRepresentableInteger
        || std::floor(size) != size) {
        return {};
    }
    return QString::number(static_cast<qulonglong>(size));
}

QVariantMap normalizeHistoryEntry(const QVariantMap &source)
{
    QVariantMap entry;
    QString historyId = source.value(QStringLiteral("history_id")).toString();
    if (historyId.isEmpty() || historyId.size() > 64)
        historyId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.insert(QStringLiteral("history_id"), historyId);

    const QString transferId = source.value(QStringLiteral("transfer_id")).toString();
    entry.insert(QStringLiteral("transfer_id"),
                 transferId.size() <= MaxHistoryTransferIdCharacters ? transferId : QString{});

    const QString direction = source.value(QStringLiteral("direction")).toString();
    entry.insert(QStringLiteral("direction"),
                 direction == QStringLiteral("incoming") || direction == QStringLiteral("outgoing")
                     ? direction : QStringLiteral("unknown"));
    entry.insert(QStringLiteral("device"),
                 boundedHistoryText(source.value(QStringLiteral("device")).toString(),
                                    MaxHistoryDeviceCharacters));
    entry.insert(QStringLiteral("timestamp"),
                 boundedHistoryText(source.value(QStringLiteral("timestamp")).toString(),
                                    MaxHistoryTimestampCharacters));
    entry.insert(QStringLiteral("status"),
                 boundedHistoryText(source.value(QStringLiteral("status")).toString(), 64));
    entry.insert(QStringLiteral("error"),
                 boundedHistoryText(source.value(QStringLiteral("error")).toString(),
                                    MaxHistoryErrorCharacters));
    entry.insert(QStringLiteral("simulated"), source.value(QStringLiteral("simulated")).toBool());

    const QStringList sourceFiles = source.value(QStringLiteral("files")).toStringList();
    const QStringList sourceSizes = source.value(QStringLiteral("sizes")).toStringList();
    const QStringList sourcePaths = source.value(QStringLiteral("paths")).toStringList();
    const int retainedCount = static_cast<int>(
        std::min<qsizetype>(sourceFiles.size(), MaxHistoryFilesPerEntry));
    QStringList files;
    QStringList sizes;
    QStringList paths;
    files.reserve(retainedCount);
    sizes.reserve(retainedCount);
    paths.reserve(retainedCount);
    for (int i = 0; i < retainedCount; ++i) {
        files.append(boundedHistoryText(sourceFiles.at(i), MaxHistoryFileNameCharacters));
        sizes.append(i < sourceSizes.size() ? safeHistorySize(sourceSizes.at(i)) : QString{});

        QString path = i < sourcePaths.size() ? sourcePaths.at(i) : QString{};
        if (entry.value(QStringLiteral("direction")).toString() != QStringLiteral("incoming")
            || entry.value(QStringLiteral("status")).toString() != QStringLiteral("completed")
            || path.size() > MaxHistoryPathCharacters || !QFileInfo(path).isAbsolute()) {
            path.clear();
        }
        paths.append(path);
    }
    entry.insert(QStringLiteral("files"), files);
    entry.insert(QStringLiteral("sizes"), sizes);
    entry.insert(QStringLiteral("paths"), paths);

    bool oldOmittedOk = false;
    const int oldOmitted = source.value(QStringLiteral("filesOmitted")).toInt(&oldOmittedOk);
    const qint64 omitted = (oldOmittedOk ? std::max(0, oldOmitted) : 0)
        + std::max<qsizetype>(0, sourceFiles.size() - retainedCount);
    entry.insert(QStringLiteral("filesOmitted"),
                 static_cast<int>(std::min<qint64>(omitted, MaxHistoryOmittedFileCount)));
    return entry;
}

qsizetype serializedHistorySize(const QVariantList &history)
{
    QJsonArray rows;
    for (const QVariant &entry : history)
        rows.append(QJsonObject::fromVariantMap(entry.toMap()));
    return QJsonDocument(rows).toJson(QJsonDocument::Compact).size();
}

QString defaultReceiveDestination()
{
    return QDir(QDir::homePath()).filePath(QStringLiteral("Downloads/AirDrop"));
}

bool secureSettingsPath(const QString &filePath)
{
    if (filePath.isEmpty())
        return false;
#ifdef Q_OS_UNIX
    const QString directoryPath = QFileInfo(filePath).absolutePath();
    QFileInfo directory(directoryPath);
    if (directory.isSymLink())
        return false;
    if (!directory.exists() && !QDir().mkpath(directoryPath))
        return false;
    directory.refresh();
    if (directory.isSymLink() || !directory.isDir()
        || directory.ownerId() != static_cast<uint>(::geteuid())) {
        return false;
    }
#ifdef Q_OS_UNIX
    const QByteArray encodedDirectory = QFile::encodeName(directoryPath);
    if (::chmod(encodedDirectory.constData(), S_IRUSR | S_IWUSR | S_IXUSR) != 0)
        return false;
#else
    const QFileDevice::Permissions directoryMode = QFileDevice::ReadOwner
        | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    if (!QFile::setPermissions(directoryPath, directoryMode))
        return false;
#endif

    QFileInfo file(filePath);
    if (file.isSymLink())
        return false;
    if (!file.exists())
        return true;
    if (!file.isFile()
        || file.ownerId() != static_cast<uint>(::geteuid())) {
        return false;
    }
#ifdef Q_OS_UNIX
    const QByteArray encodedFile = QFile::encodeName(filePath);
    return ::chmod(encodedFile.constData(), S_IRUSR | S_IWUSR) == 0;
#else
    const QFileDevice::Permissions fileMode = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    return QFile::setPermissions(filePath, fileMode);
#endif
#else
    Q_UNUSED(filePath);
    // QSettings uses the platform's per-user configuration location outside
    // Unix. Unix permissions are enforced explicitly on Unix targets.
    return true;
#endif
}

bool prepareSettings(QSettings &settings)
{
    return secureSettingsPath(settings.fileName());
}

bool syncSettings(QSettings &settings)
{
    settings.sync();
    const bool privatePath = secureSettingsPath(settings.fileName());
    return privatePath
        && settings.status() == QSettings::NoError;
}

QString helperExecutable()
{
    const QString adjacent = QCoreApplication::applicationDirPath() + QStringLiteral("/kdrop-backend");
    if (QFileInfo(adjacent).isExecutable())
        return adjacent;
#ifdef KDROP_BACKEND_INSTALL_PATH
    const QString installed = QString::fromUtf8(KDROP_BACKEND_INSTALL_PATH);
    if (QFileInfo(installed).isExecutable())
        return installed;
#endif
    return QStandardPaths::findExecutable(QStringLiteral("kdrop-backend"));
}

QString valueString(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(static_cast<qulonglong>(value.toDouble()));
    return {};
}

QStringList stringList(const QJsonArray &array)
{
    QStringList result;
    result.reserve(array.size());
    for (const auto &value : array) {
        if (value.isString())
            result.append(value.toString());
    }
    return result;
}
}

OwlyController::OwlyController(bool mockMode, QObject *parent)
    : QObject(parent)
    , m_mockMode(mockMode)
{
    connect(this, &OwlyController::backendReadyChanged, this, &OwlyController::sessionDiagnosticsChanged);
    connect(this, &OwlyController::radioActiveChanged, this, &OwlyController::sessionDiagnosticsChanged);
    connect(this, &OwlyController::discoveringChanged, this, &OwlyController::sessionDiagnosticsChanged);
    m_fallbackClock.start();
    m_visibilityTimer.setInterval(250);
    connect(&m_visibilityTimer, &QTimer::timeout, this, &OwlyController::updateVisibilityCountdown);
    if (m_mockMode) {
        m_destination = defaultReceiveDestination();
        m_visibilityDurationSeconds = DefaultVisibilityDurationSeconds;
        setBackendReady(true);
    } else {
        loadPersistentState();
    }
    m_startupTimer.setSingleShot(true);
    connect(&m_startupTimer, &QTimer::timeout, this, [this] {
        m_pendingStartRequestId.clear();
        setRadioStarting(false);
        recordSessionEvent(tr("Backend error: startup handshake timed out."));
        setError(tr("The Owly backend did not complete its startup handshake."));
        if (m_process.state() != QProcess::NotRunning)
            m_process.kill();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &OwlyController::consumeOutput);
    connect(&m_process, &QProcess::bytesWritten, this, [this](qint64) { flushCommands(); });
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray output = m_process.readAllStandardError();
        if (!output.trimmed().isEmpty())
            qWarning().noquote() << QString::fromLocal8Bit(output).trimmed();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_startupTimer.stop();
            m_pendingStartRequestId.clear();
            setRadioStarting(false);
            recordSessionEvent(tr("Backend error: helper could not start."));
            setError(tr("Could not start the Owly backend helper. Rebuild or reinstall KDrop."));
            setBackendReady(false);
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        m_startupTimer.stop();
        m_leaseOwned = m_receiverActive = m_mdnsRegistered = false;
        recordSessionEvent(tr("Backend helper exited."));
        markActiveTransfersInterrupted();
        setBackendReady(false);
        setRadioActive(false);
        setRadioStarting(false);
        m_pendingStartRequestId.clear();
        setDiscovering(false);
        setConfirmationRequired(false);
        if (!m_radioMode.isEmpty()) {
            m_radioMode.clear();
            Q_EMIT radioModeChanged();
        }
        if (!m_devices.isEmpty()) {
            m_devices.clear();
            Q_EMIT devicesChanged();
        }
        if (!m_transfers.isEmpty()) {
            m_transfers.clear();
            Q_EMIT transfersChanged();
        }
        if (!m_shutdownRequested && m_error.isEmpty()) {
            recordSessionEvent(tr("Backend error: helper stopped unexpectedly."));
            setError(tr("The Owly backend stopped unexpectedly."));
        }
        m_stdoutBuffer.clear();
        m_pendingCommandBytes.clear();
        m_commands.clear();
        m_pendingSendDetails.clear();
        m_transferHistoryIds.clear();
        m_suppressedHistoryTransferIds.clear();
        m_closeWhenFlushed = false;
        m_shutdownRequested = false;
        Q_UNUSED(exitCode);
        Q_UNUSED(status);
    });
}

OwlyController::~OwlyController()
{
    if (m_process.state() != QProcess::NotRunning) {
        // aboutToQuit() already asks the helper to stop. Closing stdin is the
        // EOF fallback, and this wait allows its bounded receiver cleanup and
        // own-lease release to finish before we force-kill it.
        m_process.closeWriteChannel();
        m_process.waitForFinished(HelperShutdownTimeoutMs);
        if (m_process.state() != QProcess::NotRunning)
            m_process.kill();
    }
}

void OwlyController::loadPersistentState()
{
    m_destination = defaultReceiveDestination();
    QSettings settings;
    if (!prepareSettings(settings)) {
        setError(tr("KDrop settings are not in a private, user-owned location."));
        return;
    }
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        setError(tr("Could not read KDrop settings."));
        return;
    }

    const QString configuredDestination = settings.value(DestinationSettingKey).toString();
    if (!configuredDestination.isEmpty() && QFileInfo(configuredDestination).isAbsolute())
        m_destination = QDir::cleanPath(configuredDestination);

    const int configuredDuration = settings.value(VisibilitySettingKey,
                                                   DefaultVisibilityDurationSeconds).toInt();
    m_visibilityDurationSeconds = validVisibilityDuration(configuredDuration)
        ? configuredDuration : DefaultVisibilityDurationSeconds;

    m_notificationsEnabled = settings.value(NotificationsSettingKey, true).toBool();
    m_minimizeToTray = settings.value(MinimizeToTraySettingKey, true).toBool();
    m_autostartEnabled = settings.value(AutostartSettingKey, false).toBool();
    const QString configuredDisplayName = validatedDisplayName(
        settings.value(DisplayNameSettingKey, QStringLiteral("KDrop Linux")).toString());
    if (!configuredDisplayName.isEmpty())
        m_displayName = configuredDisplayName;
    const int configuredRetention = settings.value(HistoryRetentionSettingKey,
                                                   MaxHistoryEntries).toInt();
    m_historyRetention = validHistoryRetention(configuredRetention)
        ? configuredRetention : MaxHistoryEntries;

    const QVariantList storedHistory = settings.value(HistorySettingKey).toList();
    bool changed = false;
    const int storedCount = static_cast<int>(
        std::min<qsizetype>(storedHistory.size(), m_historyRetention));
    m_history.reserve(storedCount);
    for (int i = 0; i < storedCount; ++i) {
        const QVariantMap source = storedHistory.at(i).toMap();
        if (source.isEmpty()) {
            changed = true;
            continue;
        }
        QVariantMap entry = normalizeHistoryEntry(source);
        if (entry.value(QStringLiteral("timestamp")).toString().isEmpty()) {
            entry.insert(QStringLiteral("timestamp"),
                         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        }
        changed |= entry != source;
        const QString status = entry.value(QStringLiteral("status")).toString();
        if (activeTransferStatus(status)) {
            entry.insert(QStringLiteral("status"), QStringLiteral("interrupted"));
            if (entry.value(QStringLiteral("error")).toString().isEmpty())
                entry.insert(QStringLiteral("error"), tr("KDrop closed before this transfer finished."));
            changed = true;
        }
        m_history.append(entry);
    }
    if (storedHistory.size() > m_historyRetention)
        changed = true;
    changed |= boundHistory();
    if (changed)
        persistHistory();
}

void OwlyController::setDestination(const QString &destination)
{
    if (destination.isEmpty() || !QFileInfo(destination).isAbsolute())
        return;
    const QString cleaned = QDir::cleanPath(destination);
    if (m_destination == cleaned)
        return;
    m_destination = cleaned;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT destinationChanged();
}

void OwlyController::setVisibilityDurationSeconds(int seconds)
{
    if (!validVisibilityDuration(seconds) || m_visibilityDurationSeconds == seconds)
        return;
    m_visibilityDurationSeconds = seconds;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT visibilityDurationSecondsChanged();
    if (m_radioActive)
        resetVisibilityDeadline();
}

bool OwlyController::persistPreferences()
{
    if (m_mockMode)
        return true;
    QSettings settings;
    if (!prepareSettings(settings))
        return false;
    settings.setValue(DestinationSettingKey, m_destination);
    settings.setValue(VisibilitySettingKey, m_visibilityDurationSeconds);
    settings.setValue(NotificationsSettingKey, m_notificationsEnabled);
    settings.setValue(MinimizeToTraySettingKey, m_minimizeToTray);
    settings.setValue(AutostartSettingKey, m_autostartEnabled);
    settings.setValue(DisplayNameSettingKey, m_displayName);
    settings.setValue(HistoryRetentionSettingKey, m_historyRetention);
    return syncSettings(settings);
}

void OwlyController::setNotificationsEnabled(bool enabled)
{
    if (m_notificationsEnabled == enabled)
        return;
    m_notificationsEnabled = enabled;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT notificationsEnabledChanged();
}

void OwlyController::setMinimizeToTray(bool enabled)
{
    if (m_minimizeToTray == enabled)
        return;
    m_minimizeToTray = enabled;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT minimizeToTrayChanged();
}

void OwlyController::setAutostartEnabled(bool enabled)
{
    if (m_autostartEnabled == enabled)
        return;
    m_autostartEnabled = enabled;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT autostartEnabledChanged();
}

void OwlyController::setDisplayName(const QString &name)
{
    const QString validated = validatedDisplayName(name);
    if (validated.isEmpty() || m_displayName == validated)
        return;
    m_displayName = validated;
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    Q_EMIT displayNameChanged();
}

void OwlyController::setHistoryRetention(int count)
{
    if (!validHistoryRetention(count) || m_historyRetention == count)
        return;
    m_historyRetention = count;
    const bool pruned = boundHistory();
    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    if (pruned) {
        persistHistory();
        publishHistoryChanged();
    }
    Q_EMIT historyRetentionChanged();
}

void OwlyController::resetSettings()
{
    const QString defaultDestination = defaultReceiveDestination();
    const bool destinationChangedValue = m_destination != defaultDestination;
    const bool visibilityChangedValue = m_visibilityDurationSeconds != DefaultVisibilityDurationSeconds;
    const bool notificationsChangedValue = !m_notificationsEnabled;
    const bool minimizeChangedValue = !m_minimizeToTray;
    const bool autostartChangedValue = m_autostartEnabled;
    const bool displayNameChangedValue = m_displayName != QStringLiteral("KDrop Linux");
    const bool retentionChangedValue = m_historyRetention != MaxHistoryEntries;

    m_destination = defaultDestination;
    m_visibilityDurationSeconds = DefaultVisibilityDurationSeconds;
    m_notificationsEnabled = true;
    m_minimizeToTray = true;
    m_autostartEnabled = false;
    m_displayName = QStringLiteral("KDrop Linux");
    m_historyRetention = MaxHistoryEntries;
    const bool pruned = boundHistory();

    if (!persistPreferences())
        setError(tr("Could not save private KDrop settings."));
    if (pruned)
        persistHistory();

    if (destinationChangedValue)
        Q_EMIT destinationChanged();
    if (visibilityChangedValue) {
        Q_EMIT visibilityDurationSecondsChanged();
        if (m_radioActive)
            resetVisibilityDeadline();
    }
    if (notificationsChangedValue)
        Q_EMIT notificationsEnabledChanged();
    if (minimizeChangedValue)
        Q_EMIT minimizeToTrayChanged();
    if (autostartChangedValue)
        Q_EMIT autostartEnabledChanged();
    if (displayNameChangedValue)
        Q_EMIT displayNameChanged();
    if (retentionChangedValue)
        Q_EMIT historyRetentionChanged();
    if (pruned)
        publishHistoryChanged();
}

void OwlyController::clearHistory()
{
    for (const QVariant &entry : m_transfers) {
        const QVariantMap transfer = entry.toMap();
        const QString status = transfer.value(QStringLiteral("state")).toString();
        if (activeTransferStatus(status))
            m_suppressedHistoryTransferIds.insert(
                transfer.value(QStringLiteral("transfer_id")).toString());
    }
    m_transferHistoryIds.clear();
    m_history.clear();
    persistHistory();
    publishHistoryChanged();
}

void OwlyController::removeHistoryEntry(const QString &historyId)
{
    auto history = m_history;
    const auto found = std::find_if(history.begin(), history.end(), [&historyId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("history_id")).toString() == historyId;
    });
    if (found == history.end())
        return;

    const QVariantMap removed = found->toMap();
    const QString transferId = removed.value(QStringLiteral("transfer_id")).toString();
    if (activeTransferStatus(removed.value(QStringLiteral("status")).toString()))
        m_suppressedHistoryTransferIds.insert(transferId);
    if (m_transferHistoryIds.value(transferId) == historyId)
        m_transferHistoryIds.remove(transferId);
    history.erase(found);
    m_history = history;
    persistHistory();
    publishHistoryChanged();
}

QString OwlyController::validatedHistoryFilePath(const QString &historyId, int index) const
{
    const auto found = std::find_if(m_history.cbegin(), m_history.cend(), [&historyId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("history_id")).toString() == historyId;
    });
    if (found == m_history.cend())
        return {};
    const QVariantMap entry = found->toMap();
    if (entry.value(QStringLiteral("direction")).toString() != QStringLiteral("incoming")
        || entry.value(QStringLiteral("status")).toString() != QStringLiteral("completed")) {
        return {};
    }
    const QStringList paths = entry.value(QStringLiteral("paths")).toStringList();
    if (index < 0 || index >= paths.size() || paths.at(index).isEmpty()
        || !QFileInfo(paths.at(index)).isAbsolute())
        return {};
    return paths.at(index);
}

void OwlyController::requestOpenReceivedFile(const QString &historyId, int index)
{
    const QString path = validatedHistoryFilePath(historyId, index);
    if (!path.isEmpty())
        Q_EMIT openReceivedFileRequested(path);
}

void OwlyController::requestRevealReceivedFile(const QString &historyId, int index)
{
    const QString path = validatedHistoryFilePath(historyId, index);
    if (!path.isEmpty())
        Q_EMIT revealReceivedFileRequested(path);
}

void OwlyController::requestOpenReceiveFolder()
{
    Q_EMIT openReceiveFolderRequested();
}

void OwlyController::persistHistory()
{
    if (m_mockMode)
        return;
    boundHistory();
    QSettings settings;
    if (!prepareSettings(settings)) {
        setError(tr("Could not save private KDrop settings."));
        return;
    }
    settings.setValue(HistorySettingKey, m_history);
    if (!syncSettings(settings))
        setError(tr("Could not save private KDrop settings."));
}

void OwlyController::addHistoryEntry(const QString &transferId, const QString &direction,
                                     const QString &device, const QStringList &files,
                                     const QStringList &sizes, const QString &status,
                                     const QString &error)
{
    if (transferId.isEmpty() || transferId.size() > MaxHistoryTransferIdCharacters
        || m_suppressedHistoryTransferIds.contains(transferId))
        return;

    const QString existingId = m_transferHistoryIds.value(transferId);
    if (!existingId.isEmpty()) {
        updateHistoryForTransfer(transferId,
                                 {{QStringLiteral("direction"), direction},
                                  {QStringLiteral("device"), device},
                                  {QStringLiteral("files"), files},
                                  {QStringLiteral("sizes"), sizes},
                                  {QStringLiteral("filesOmitted"), 0},
                                  {QStringLiteral("status"), status},
                                  {QStringLiteral("error"), error},
                                  {QStringLiteral("simulated"), m_mockMode}});
        return;
    }

    QVariantMap entry = normalizeHistoryEntry(
        {{QStringLiteral("history_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
         {QStringLiteral("transfer_id"), transferId},
         {QStringLiteral("direction"), direction},
         {QStringLiteral("device"), device},
         {QStringLiteral("files"), files},
         {QStringLiteral("sizes"), sizes},
         {QStringLiteral("timestamp"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
         {QStringLiteral("status"), status},
         {QStringLiteral("error"), error},
         {QStringLiteral("simulated"), m_mockMode}});
    const QString historyId = entry.value(QStringLiteral("history_id")).toString();
    m_transferHistoryIds.insert(transferId, historyId);
    m_history.prepend(entry);
    boundHistory();
    persistHistory();
    publishHistoryChanged();
}

void OwlyController::updateHistoryForTransfer(const QString &transferId, const QVariantMap &changes)
{
    if (transferId.isEmpty())
        return;

    const QString status = changes.value(QStringLiteral("status")).toString();
    if (m_suppressedHistoryTransferIds.contains(transferId)) {
        if (!status.isEmpty() && !activeTransferStatus(status))
            m_suppressedHistoryTransferIds.remove(transferId);
        return;
    }

    const QString historyId = m_transferHistoryIds.value(transferId);
    if (historyId.isEmpty())
        return;
    auto history = m_history;
    const auto found = std::find_if(history.begin(), history.end(), [&historyId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("history_id")).toString() == historyId;
    });
    if (found == history.end()) {
        m_transferHistoryIds.remove(transferId);
        return;
    }

    QVariantMap entry = found->toMap();
    bool changed = false;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        if (entry.value(it.key()) == it.value())
            continue;
        entry.insert(it.key(), it.value());
        changed = true;
    }
    entry = normalizeHistoryEntry(entry);
    if (!changed && entry == found->toMap()) {
        if (!status.isEmpty() && !activeTransferStatus(status))
            m_transferHistoryIds.remove(transferId);
        return;
    }
    *found = entry;
    m_history = history;
    if (!status.isEmpty() && !activeTransferStatus(status))
        m_transferHistoryIds.remove(transferId);
    boundHistory();
    persistHistory();
    publishHistoryChanged();
}

bool OwlyController::boundHistory()
{
    const QVariantList original = m_history;
    if (m_history.size() > m_historyRetention)
        m_history = m_history.mid(0, m_historyRetention);
    while (!m_history.isEmpty() && serializedHistorySize(m_history) > MaxHistorySerializedBytes)
        m_history.removeLast();

    QSet<QString> retainedHistoryIds;
    for (const QVariant &stored : m_history)
        retainedHistoryIds.insert(stored.toMap().value(QStringLiteral("history_id")).toString());
    for (auto it = m_transferHistoryIds.begin(); it != m_transferHistoryIds.end();) {
        if (!retainedHistoryIds.contains(it.value()))
            it = m_transferHistoryIds.erase(it);
        else
            ++it;
    }
    return original != m_history;
}

void OwlyController::markActiveTransfersInterrupted()
{
    auto transfers = m_transfers;
    bool changed = false;
    for (QVariant &entry : transfers) {
        QVariantMap transfer = entry.toMap();
        if (!activeTransferStatus(transfer.value(QStringLiteral("state")).toString()))
            continue;
        const QString transferId = transfer.value(QStringLiteral("transfer_id")).toString();
        const QString error = tr("KDrop stopped before this transfer finished.");
        transfer.insert(QStringLiteral("state"), QStringLiteral("interrupted"));
        transfer.insert(QStringLiteral("error"), error);
        entry = transfer;
        updateHistoryForTransfer(transferId, {{QStringLiteral("status"), QStringLiteral("interrupted")},
                                              {QStringLiteral("error"), error}});
        changed = true;
    }
    if (changed) {
        m_transfers = transfers;
        Q_EMIT transfersChanged();
    }
}

void OwlyController::publishHistoryChanged()
{
    Q_EMIT historyChanged();
}

QString OwlyController::deviceNameForPeer(const QString &peerId) const
{
    const auto peer = std::find_if(m_devices.cbegin(), m_devices.cend(), [&peerId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("peer_id")).toString() == peerId;
    });
    if (peer == m_devices.cend())
        return peerId;
    const QString name = peer->toMap().value(QStringLiteral("name")).toString();
    return name.isEmpty() ? peerId : name;
}

QString OwlyController::transferState(const QString &transferId) const
{
    const auto found = std::find_if(m_transfers.cbegin(), m_transfers.cend(), [&transferId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("transfer_id")).toString() == transferId;
    });
    return found == m_transfers.cend()
        ? QString{}
        : found->toMap().value(QStringLiteral("state")).toString();
}

QProcessEnvironment OwlyController::helperProcessEnvironment() const
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("KDROP_DEVICE_NAME"), m_displayName);
    return environment;
}

void OwlyController::ensureProcess()
{
    if (m_mockMode)
        return;
    if (m_process.state() != QProcess::NotRunning)
        return;
    const QString program = helperExecutable();
    if (program.isEmpty()) {
        m_pendingStartRequestId.clear();
        setRadioStarting(false);
        setError(tr("The KDrop Owly helper is missing. Build or reinstall the application."));
        return;
    }
    m_shutdownRequested = false;
    m_stdoutBuffer.clear();
    m_pendingCommandBytes.clear();
    m_closeWhenFlushed = false;
    m_process.setProcessChannelMode(QProcess::SeparateChannels);
    m_process.setProcessEnvironment(helperProcessEnvironment());
    m_process.start(program, {});
    m_startupTimer.start(5000);
}

QString OwlyController::enqueueCommand(QJsonObject command)
{
    if (m_mockMode)
        return {};
    if (!command.contains(QStringLiteral("request_id")))
        command.insert(QStringLiteral("request_id"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString requestId = valueString(command.value(QStringLiteral("request_id")));
    m_commands.enqueue(command);
    ensureProcess();
    if (m_process.state() == QProcess::NotRunning)
        return {};
    flushCommands();
    return requestId;
}

void OwlyController::flushCommands()
{
    if (!m_backendReady || m_process.state() != QProcess::Running)
        return;
    while (true) {
        if (m_pendingCommandBytes.isEmpty()) {
            if (m_commands.isEmpty())
                break;
            QByteArray line = QJsonDocument(m_commands.dequeue()).toJson(QJsonDocument::Compact);
            line.append('\n');
            if (line.size() > MaxMessageBytes) {
                setError(tr("The command to the Owly backend is too large."));
                continue;
            }
            m_pendingCommandBytes = std::move(line);
        }

        const qint64 accepted = m_process.write(m_pendingCommandBytes);
        if (accepted < 0) {
            setError(tr("Could not send a command to the Owly backend."));
            m_pendingCommandBytes.clear();
            m_commands.clear();
            m_pendingStartRequestId.clear();
            setRadioStarting(false);
            break;
        }
        if (accepted == 0)
            break;
        m_pendingCommandBytes.remove(0, accepted);
        if (!m_pendingCommandBytes.isEmpty())
            break; // Resume when QProcess drains its write buffer.
    }

    if (m_closeWhenFlushed && m_pendingCommandBytes.isEmpty() && m_commands.isEmpty()) {
        m_closeWhenFlushed = false;
        m_process.closeWriteChannel();
    }
}

void OwlyController::consumeOutput()
{
    m_stdoutBuffer.append(m_process.readAllStandardOutput());
    if (m_stdoutBuffer.size() > MaxMessageBytes && !m_stdoutBuffer.contains('\n')) {
        setError(tr("The Owly backend sent an oversized message."));
        m_process.kill();
        return;
    }
    while (true) {
        const qsizetype newline = m_stdoutBuffer.indexOf('\n');
        if (newline < 0)
            break;
        if (newline > MaxMessageBytes) {
            setError(tr("The Owly backend sent an oversized message."));
            m_process.kill();
            return;
        }
        const QByteArray line = m_stdoutBuffer.left(newline);
        m_stdoutBuffer.remove(0, newline + 1);
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            setError(tr("The Owly backend sent invalid JSON."));
            m_process.kill();
            return;
        }
        handleMessage(document.object());
    }
    if (m_stdoutBuffer.size() > MaxMessageBytes) {
        setError(tr("The Owly backend sent an oversized message."));
        m_process.kill();
    }
}

void OwlyController::handleMessage(const QJsonObject &message)
{
    const QString event = message.value(QStringLiteral("event")).toString();
    if (event == QStringLiteral("backend.ready")) {
        if (message.value(QStringLiteral("protocol_version")).toInt(-1) != ProtocolVersion) {
            setError(tr("The Owly backend protocol version is not supported."));
            m_process.kill();
            return;
        }
        m_startupTimer.stop();
        // Keep only numeric semantic-version characters in the shareable report.
        const auto version = [](const QJsonValue &value) {
            const QString text = value.toString();
            if (text.isEmpty() || text.size() > 24)
                return QString{};
            for (const QChar ch : text)
                if ((ch < QLatin1Char('0') || ch > QLatin1Char('9')) && ch != QLatin1Char('.'))
                    return QString{};
            return text;
        };
        m_backendVersion = version(message.value(QStringLiteral("backend_version")));
        m_owlyVersion = version(message.value(QStringLiteral("owly_version")));
        recordSessionEvent(tr("Backend handshake completed."));
        setBackendReady(true);
        setError({});
        flushCommands();
        return;
    }
    if (!m_backendReady) {
        setError(tr("The Owly backend sent events before its protocol handshake."));
        m_process.kill();
        return;
    }

    if (event == QStringLiteral("radio.diagnostics")) {
        Q_EMIT diagnosticsReceived(message.value(QStringLiteral("report")).toObject().toVariantMap());
    } else if (event == QStringLiteral("radio.confirmation_required")) {
        if (m_pendingStartRequestId.isEmpty()
            || message.value(QStringLiteral("request_id")).toString() == m_pendingStartRequestId) {
            m_pendingStartRequestId.clear();
            setRadioStarting(false);
        }
        m_radioMode = message.value(QStringLiteral("mode")).toString(QStringLiteral("unknown"));
        Q_EMIT radioModeChanged();
        setConfirmationRequired(true);
    } else if (event == QStringLiteral("radio.started")) {
        m_pendingStartRequestId.clear();
        setRadioStarting(false);
        const QString mode = message.value(QStringLiteral("mode")).toString();
        if (!mode.isEmpty() && m_radioMode != mode) {
            m_radioMode = mode;
            Q_EMIT radioModeChanged();
        }
        m_leaseOwned = message.value(QStringLiteral("radio_owned")).toBool();
        m_receiverActive = message.value(QStringLiteral("receiver_active")).toBool();
        m_mdnsRegistered = message.value(QStringLiteral("mdns_registered")).toBool();
        const bool ready = m_leaseOwned && m_receiverActive && m_mdnsRegistered;
        setRadioActive(ready);
        if (ready) {
            resetVisibilityDeadline();
            recordSessionEvent(tr("Receiver listening and mDNS registered."));
        } else {
            setError(tr("Receiver startup did not confirm both the listener and mDNS registration."));
            recordSessionEvent(tr("Receiver readiness check failed."));
            if (m_leaseOwned)
                stopRadio();
        }
        setConfirmationRequired(false);
        if (message.contains(QStringLiteral("destination"))) {
            setDestination(message.value(QStringLiteral("destination")).toString());
        }
    } else if (event == QStringLiteral("stopped") || event == QStringLiteral("session.ended")) {
        m_leaseOwned = message.value(QStringLiteral("radio_owned")).toBool();
        m_receiverActive = m_mdnsRegistered = false;
        if (event == QStringLiteral("session.ended")) {
            markActiveTransfersInterrupted();
            const QString code = message.value(QStringLiteral("code")).toString();
            QString reason;
            if (code == QStringLiteral("lease_ended"))
                reason = tr("Owly ended the radio lease.");
            else if (code == QStringLiteral("daemon_unreachable"))
                reason = tr("Lost contact with the Owly radio service.");
            else if (code == QStringLiteral("release_unconfirmed"))
                reason = tr("Receiver stopped. Owly did not confirm radio release; retry cleanup.");
            else
                reason = tr("The AirDrop receiver stopped unexpectedly.");
            recordSessionEvent(reason);
            setError(reason);
        } else {
            recordSessionEvent(tr("AirDrop session stopped."));
        }
        m_pendingStartRequestId.clear();
        setRadioStarting(false);
        setRadioActive(false);
        setDiscovering(false);
        setConfirmationRequired(false);
        if (!m_devices.isEmpty()) {
            m_devices.clear();
            Q_EMIT devicesChanged();
        }
    } else if (event == QStringLiteral("discovery.started")) {
        setDiscovering(true);
        if (!m_mockMode) {
            recordSessionEvent(message.value(QStringLiteral("ble_active")).toBool()
                ? tr("Discovery started with Bluetooth wake.")
                : tr("Discovery started without Bluetooth wake. Check that Bluetooth is on."));
        }
    } else if (event == QStringLiteral("discovery.warning")) {
        recordSessionEvent(message.value(QStringLiteral("code")).toString() == QStringLiteral("mdns_unavailable")
            ? tr("mDNS browsing is unavailable.") : tr("Owly’s list of AWDL peers is unavailable."));
    } else if (event == QStringLiteral("discovery.finished")) {
        recordSessionEvent(tr("Search ended with %1 confirmed receivers.").arg(m_devices.size()));
        setDiscovering(false);
    } else if (event == QStringLiteral("device.found")) {
        const QString peerId = message.value(QStringLiteral("peer_id")).toString();
        if (!peerId.isEmpty()) {
            QVariantMap device = message.toVariantMap();
            auto list = m_devices;
            const auto existing = std::find_if(list.begin(), list.end(), [&peerId](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("peer_id")).toString() == peerId;
            });
            if (existing == list.end())
                list.append(device);
            else
                *existing = device;
            m_devices = list;
            Q_EMIT devicesChanged();
        }
    } else if (event == QStringLiteral("device.lost")) {
        const QString peerId = message.value(QStringLiteral("peer_id")).toString();
        auto list = m_devices;
        list.erase(std::remove_if(list.begin(), list.end(), [&peerId](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("peer_id")).toString() == peerId;
        }), list.end());
        m_devices = list;
        Q_EMIT devicesChanged();
    } else if (event == QStringLiteral("transfer.incoming")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        const auto sender = message.value(QStringLiteral("sender")).toObject();
        const QString senderName = sender.value(QStringLiteral("name")).toString();
        const QString senderModel = sender.value(QStringLiteral("model")).toString();
        const auto files = message.value(QStringLiteral("files")).toArray();
        const QStringList urls = stringList(message.value(QStringLiteral("urls")).toArray());
        QStringList names;
        QStringList sizes;
        for (const auto &file : files) {
            const auto object = file.toObject();
            names.append(object.value(QStringLiteral("name")).toString());
            sizes.append(fileSizeString(object.value(QStringLiteral("size"))));
        }
        updateTransfer(id, {{QStringLiteral("transfer_id"), id},
                            {QStringLiteral("direction"), QStringLiteral("incoming")},
                            {QStringLiteral("state"), QStringLiteral("waiting")},
                            {QStringLiteral("simulated"), message.value(QStringLiteral("simulated")).toBool() || m_mockMode},
                            {QStringLiteral("sender"), senderName},
                            {QStringLiteral("senderModel"), senderModel},
                            {QStringLiteral("files"), names},
                            {QStringLiteral("sizes"), sizes},
                            {QStringLiteral("urls"), urls},
                            {QStringLiteral("authorizationTimeoutSeconds"),
                             message.value(QStringLiteral("authorization_timeout_seconds")).toInt()},
                            {QStringLiteral("progressAvailable"), false}});
        addHistoryEntry(id, QStringLiteral("incoming"), senderName, names, sizes,
                        QStringLiteral("waiting"));
        Q_EMIT incomingOffer(id, senderName, names, sizes);
    } else if (event == QStringLiteral("transfer.started")) {
        const QString id = message.value(QStringLiteral("transfer_id")).toString();
        const QString requestId = message.value(QStringLiteral("request_id")).toString();
        const QVariantMap details = m_pendingSendDetails.take(requestId);
        const QString peerId = message.value(QStringLiteral("peer_id")).toString();
        QString device = details.value(QStringLiteral("device")).toString();
        if (device.isEmpty())
            device = deviceNameForPeer(peerId);
        const QStringList names = details.value(QStringLiteral("files")).toStringList();
        const QStringList sizes = details.value(QStringLiteral("sizes")).toStringList();
        updateTransfer(id, {{QStringLiteral("transfer_id"), id},
                            {QStringLiteral("request_id"), requestId},
                            {QStringLiteral("direction"), QStringLiteral("outgoing")},
                            {QStringLiteral("state"), QStringLiteral("sending")},
                            {QStringLiteral("simulated"), message.value(QStringLiteral("simulated")).toBool() || m_mockMode},
                            {QStringLiteral("peer_id"), peerId},
                            {QStringLiteral("peer_name"), device},
                            {QStringLiteral("files"), names},
                            {QStringLiteral("sizes"), sizes},
                            {QStringLiteral("progressUnit"), message.value(QStringLiteral("progress_unit")).toString()},
                            {QStringLiteral("progressAvailable"), false}});
        addHistoryEntry(id, QStringLiteral("outgoing"), device, names, sizes,
                        QStringLiteral("sending"));
        if (!requestId.isEmpty())
            Q_EMIT sendRequestStarted(requestId, id);
    } else if (event == QStringLiteral("transfer.stage")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        const QString stage = message.value(QStringLiteral("stage")).toString();
        updateTransfer(id, {{QStringLiteral("stage"), stage}});
    } else if (event == QStringLiteral("transfer.accepted")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("transferring")},
                            {QStringLiteral("stage"), QStringLiteral("uploading")}});
        updateHistoryForTransfer(id, {{QStringLiteral("status"), QStringLiteral("transferring")} });
    } else if (event == QStringLiteral("transfer.progress")) {
        updateTransfer(valueString(message.value(QStringLiteral("transfer_id"))),
                       {{QStringLiteral("sent"), message.value(QStringLiteral("sent")).toVariant()},
                        {QStringLiteral("total"), message.value(QStringLiteral("total")).toVariant()},
                        {QStringLiteral("progressUnit"), message.value(QStringLiteral("unit")).toString()},
                        {QStringLiteral("progressAvailable"), true}});
    } else if (event == QStringLiteral("transfer.response")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        const QString status = message.value(QStringLiteral("accepted")).toBool()
            ? QStringLiteral("accepted") : QStringLiteral("declined");
        updateTransfer(id, {{QStringLiteral("state"), status} });
        updateHistoryForTransfer(id, {{QStringLiteral("status"), status} });
    } else if (event == QStringLiteral("transfer.withdrawn")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("withdrawn")} });
        updateHistoryForTransfer(id, {{QStringLiteral("status"), QStringLiteral("withdrawn")} });
    } else if (event == QStringLiteral("transfer.completed")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        const QStringList paths = stringList(message.value(QStringLiteral("files")).toArray());
        const QStringList urls = stringList(message.value(QStringLiteral("urls")).toArray());
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("completed")},
                            {QStringLiteral("files"), paths},
                            {QStringLiteral("urls"), urls}});
        QVariantMap completedHistory{{QStringLiteral("status"), QStringLiteral("completed")}};
        const QString historyId = m_transferHistoryIds.value(id);
        const auto historyEntry = std::find_if(m_history.cbegin(), m_history.cend(), [&historyId](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("history_id")).toString() == historyId;
        });
        if (historyEntry != m_history.cend()
            && historyEntry->toMap().value(QStringLiteral("direction")).toString() == QStringLiteral("incoming")) {
            completedHistory.insert(QStringLiteral("paths"), paths);
            if (!paths.isEmpty()) {
                QStringList receivedNames;
                QStringList receivedSizes;
                for (const QString &path : paths) {
                    const QFileInfo info(path);
                    receivedNames.append(info.fileName());
                    receivedSizes.append(info.exists() && info.isFile() && info.size() >= 0
                                             ? QString::number(info.size()) : QString{});
                }
                completedHistory.insert(QStringLiteral("files"), receivedNames);
                completedHistory.insert(QStringLiteral("sizes"), receivedSizes);
                completedHistory.insert(QStringLiteral("filesOmitted"), 0);
            }
        }
        updateHistoryForTransfer(id, completedHistory);
        Q_EMIT transferCompleted(id, paths, urls);
    } else if (event == QStringLiteral("transfer.declined_or_timed_out")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("declinedOrTimedOut")},
                            {QStringLiteral("stage"), QString{}}});
        updateHistoryForTransfer(id, {{QStringLiteral("status"), QStringLiteral("declinedOrTimedOut")} });
    } else if (event == QStringLiteral("transfer.cancelled")) {
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("cancelled")},
                            {QStringLiteral("stage"), QString{}}});
        updateHistoryForTransfer(id, {{QStringLiteral("status"), QStringLiteral("cancelled")} });
    } else if (event == QStringLiteral("transfer.failed") || event == QStringLiteral("error")) {
        if (message.contains(QStringLiteral("radio_owned"))) {
            m_leaseOwned = message.value(QStringLiteral("radio_owned")).toBool();
            Q_EMIT sessionDiagnosticsChanged();
        }
        if (event == QStringLiteral("error") && !m_pendingStartRequestId.isEmpty()
            && message.value(QStringLiteral("request_id")).toString() == m_pendingStartRequestId) {
            m_pendingStartRequestId.clear();
            setRadioStarting(false);
        }
        if (event == QStringLiteral("error")) {
            const QString requestId = message.value(QStringLiteral("request_id")).toString();
            const QVariantMap details = m_pendingSendDetails.take(requestId);
            if (!details.isEmpty()) {
                const QString error = message.value(QStringLiteral("message")).toString();
                addHistoryEntry(requestId, QStringLiteral("outgoing"),
                                details.value(QStringLiteral("device")).toString(),
                                details.value(QStringLiteral("files")).toStringList(),
                                details.value(QStringLiteral("sizes")).toStringList(),
                                QStringLiteral("failed"), error);
                Q_EMIT sendRequestFailed(requestId, error);
            }
        }
        const QString id = valueString(message.value(QStringLiteral("transfer_id")));
        const QString details = message.value(QStringLiteral("message")).toString(
            message.value(QStringLiteral("reason")).toString());
        updateTransfer(id, {{QStringLiteral("state"), QStringLiteral("failed")},
                            {QStringLiteral("error"), details}});
        updateHistoryForTransfer(id, {{QStringLiteral("status"), QStringLiteral("failed")},
                                      {QStringLiteral("error"), details}});
        recordSessionEvent(event == QStringLiteral("error")
            ? tr("Backend error: command failed.") : tr("Transfer failed."));
        setError(details);
        Q_EMIT transferFailed(id, details);
    }
    Q_EMIT backendEvent(message.toVariantMap());
}

void OwlyController::probe()
{
    setError({});
    if (m_mockMode) {
        setBackendReady(true);
        Q_EMIT backendEvent({{QStringLiteral("event"), QStringLiteral("mock.ready")},
                             {QStringLiteral("simulated"), true}});
        return;
    }
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("probe")}});
}

void OwlyController::startRadio(const QString &destination)
{
    if (m_radioActive || m_radioStarting || m_confirmationRequired)
        return;
    setDestination(destination);
    setConfirmationRequired(false);
    setRadioStarting(true);
    setError({});
    if (m_mockMode) {
        const QString requestId = QStringLiteral("mock-start-%1").arg(++m_mockStartCounter);
        m_pendingStartRequestId = requestId;
        QTimer::singleShot(150, this, [this, requestId] {
            if (!m_mockMode || !m_radioStarting || m_pendingStartRequestId != requestId)
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("radio.confirmation_required")},
                           {QStringLiteral("request_id"), requestId},
                           {QStringLiteral("mode"), QStringLiteral("exclusive")},
                           {QStringLiteral("simulated"), true}});
        });
        return;
    }
    m_pendingStartRequestId = enqueueCommand({{QStringLiteral("command"), QStringLiteral("start")},
                                              {QStringLiteral("destination"), destination},
                                              {QStringLiteral("display_name"), m_displayName}});
}

void OwlyController::confirmRadioStart()
{
    if (!m_confirmationRequired)
        return;
    setConfirmationRequired(false);
    setRadioStarting(true);
    if (m_mockMode) {
        const QString requestId = QStringLiteral("mock-confirm-%1").arg(++m_mockStartCounter);
        m_pendingStartRequestId = requestId;
        QTimer::singleShot(150, this, [this, requestId] {
            if (!m_mockMode || !m_radioStarting || m_pendingStartRequestId != requestId)
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("radio.started")},
                           {QStringLiteral("request_id"), requestId},
                           {QStringLiteral("mode"), QStringLiteral("mock")},
                           {QStringLiteral("radio_owned"), true},
                           {QStringLiteral("receiver_active"), true},
                           {QStringLiteral("mdns_registered"), true},
                           {QStringLiteral("destination"), m_destination},
                           {QStringLiteral("display_name"), m_displayName},
                           {QStringLiteral("simulated"), true}});
        });
        return;
    }
    m_pendingStartRequestId = enqueueCommand({{QStringLiteral("command"), QStringLiteral("start")},
                                              {QStringLiteral("destination"), m_destination},
                                              {QStringLiteral("display_name"), m_displayName},
                                              {QStringLiteral("confirm_exclusive"), true}});
}

void OwlyController::stopRadio()
{
    clearVisibilityDeadline();
    if (m_mockMode) {
        ++m_mockDiscoveryGeneration;
        m_pendingStartRequestId.clear();
        setRadioStarting(false);
        setConfirmationRequired(false);
        const QVariantList activeTransfers = m_transfers;
        for (const QVariant &stored : activeTransfers) {
            const QVariantMap transfer = stored.toMap();
            const QString transferId = transfer.value(QStringLiteral("transfer_id")).toString();
            const QString status = transfer.value(QStringLiteral("state")).toString();
            if (!activeTransferStatus(status))
                continue;
            handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.cancelled")},
                           {QStringLiteral("transfer_id"), transferId},
                           {QStringLiteral("simulated"), true}});
        }
        handleMessage({{QStringLiteral("event"), QStringLiteral("stopped")},
                       {QStringLiteral("simulated"), true}});
        if (!m_radioMode.isEmpty()) {
            m_radioMode.clear();
            Q_EMIT radioModeChanged();
        }
        return;
    }
    m_pendingStartRequestId.clear();
    setRadioStarting(false);
    setConfirmationRequired(false);
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("stop")}});
}

void OwlyController::discover(int durationSeconds)
{
    if (m_mockMode) {
        if (!m_radioActive) {
            setError(tr("Start the simulated AirDrop session before discovering devices."));
            return;
        }
        setError({});
        const quint64 generation = ++m_mockDiscoveryGeneration;
        handleMessage({{QStringLiteral("event"), QStringLiteral("discovery.started")},
                       {QStringLiteral("simulated"), true}});
        const auto scheduleDevice = [this, generation](int delay, const QString &peerId,
                                                        const QString &name) {
            QTimer::singleShot(delay, this, [this, generation, peerId, name] {
                if (!m_mockMode || generation != m_mockDiscoveryGeneration || !m_radioActive)
                    return;
                handleMessage({{QStringLiteral("event"), QStringLiteral("device.found")},
                               {QStringLiteral("peer_id"), peerId},
                               {QStringLiteral("name"), name},
                               {QStringLiteral("capabilities"), QJsonObject{
                                    {QStringLiteral("airdrop"), true},
                                    {QStringLiteral("supports_dvzip"), false}}},
                               {QStringLiteral("simulated"), true}});
            });
        };
        scheduleDevice(100, QStringLiteral("mock-peer-iphone"), QStringLiteral("Demo iPhone"));
        scheduleDevice(250, QStringLiteral("mock-peer-mac"), QStringLiteral("Demo Mac"));
        scheduleDevice(350, QStringLiteral("mock-peer-failure"), QStringLiteral("Demo Unavailable"));
        QTimer::singleShot(650, this, [this, generation] {
            if (!m_mockMode || generation != m_mockDiscoveryGeneration || !m_radioActive)
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("device.lost")},
                           {QStringLiteral("peer_id"), QStringLiteral("mock-peer-mac")},
                           {QStringLiteral("simulated"), true}});
        });
        QTimer::singleShot(400, this, [this, generation] {
            if (!m_mockMode || generation != m_mockDiscoveryGeneration || !m_radioActive)
                return;
            const QString transferId = QStringLiteral("mock-incoming-%1").arg(++m_mockIncomingCounter);
            handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.incoming")},
                           {QStringLiteral("transfer_id"), transferId},
                           {QStringLiteral("sender"), QJsonObject{
                                {QStringLiteral("name"), QStringLiteral("Demo Sender")},
                                {QStringLiteral("model"), QStringLiteral("Simulated AirDrop Device")}}},
                           {QStringLiteral("files"), QJsonArray{
                                QJsonObject{{QStringLiteral("name"), QStringLiteral("demo-photo.jpg")},
                                            {QStringLiteral("size"), 2048}},
                                QJsonObject{{QStringLiteral("name"), QStringLiteral("demo-notes.pdf")},
                                            {QStringLiteral("size"), 8192}}}},
                           {QStringLiteral("authorization_timeout_seconds"), 3},
                           {QStringLiteral("simulated"), true}});
            QTimer::singleShot(3000, this, [this, transferId] {
                if (transferState(transferId) != QStringLiteral("waiting"))
                    return;
                handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.declined_or_timed_out")},
                               {QStringLiteral("transfer_id"), transferId},
                               {QStringLiteral("simulated"), true}});
            });
        });
        QTimer::singleShot(1200, this, [this, generation] {
            if (m_mockMode && generation == m_mockDiscoveryGeneration)
                handleMessage({{QStringLiteral("event"), QStringLiteral("discovery.finished")},
                               {QStringLiteral("simulated"), true}});
        });
        Q_UNUSED(durationSeconds);
        return;
    }
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("discover")},
                    {QStringLiteral("duration_seconds"), durationSeconds}});
}

QString OwlyController::sendFiles(const QString &peerId, const QStringList &files)
{
    if (m_mockMode) {
        if (!m_radioActive) {
            setError(tr("Start the simulated AirDrop session before sending files."));
            return {};
        }
        if (files.isEmpty())
            return {};
        setError({});
        const QString transferId = QStringLiteral("mock-outgoing-%1").arg(++m_mockOutgoingCounter);
        const QString requestId = QStringLiteral("mock-request-%1").arg(m_mockOutgoingCounter);
        QStringList names;
        QStringList sizes;
        for (const QString &file : files) {
            names.append(QFileInfo(file).fileName());
            sizes.append(QString{});
        }
        m_pendingSendDetails.insert(requestId,
                                    {{QStringLiteral("device"), deviceNameForPeer(peerId)},
                                     {QStringLiteral("files"), names},
                                     {QStringLiteral("sizes"), sizes}});
        handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.started")},
                       {QStringLiteral("request_id"), requestId},
                       {QStringLiteral("transfer_id"), transferId},
                       {QStringLiteral("peer_id"), peerId},
                       {QStringLiteral("progress_unit"), QStringLiteral("simulated_bytes")},
                       {QStringLiteral("simulated"), true}});

        if (peerId == QStringLiteral("mock-peer-failure")) {
            QTimer::singleShot(500, this, [this, transferId] {
                if (!activeTransferStatus(transferState(transferId)))
                    return;
                handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.failed")},
                               {QStringLiteral("transfer_id"), transferId},
                               {QStringLiteral("reason"), tr("The simulated device rejected this transfer.")},
                               {QStringLiteral("simulated"), true}});
            });
            return requestId;
        }
        QTimer::singleShot(100, this, [this, transferId] {
            if (transferState(transferId) != QStringLiteral("sending"))
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.accepted")},
                           {QStringLiteral("transfer_id"), transferId},
                           {QStringLiteral("simulated"), true}});
        });
        const QList<QPair<int, int>> progressSteps{{300, 25}, {500, 60}, {700, 100}};
        for (const auto &step : progressSteps) {
            const int delay = step.first;
            const int sent = step.second;
            QTimer::singleShot(delay, this, [this, transferId, sent] {
                if (transferState(transferId) != QStringLiteral("transferring"))
                    return;
                handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.progress")},
                               {QStringLiteral("transfer_id"), transferId},
                               {QStringLiteral("sent"), sent},
                               {QStringLiteral("total"), 100},
                               {QStringLiteral("unit"), QStringLiteral("simulated_bytes")},
                               {QStringLiteral("simulated"), true}});
            });
        }
        QTimer::singleShot(900, this, [this, transferId] {
            if (transferState(transferId) != QStringLiteral("transferring"))
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.completed")},
                           {QStringLiteral("transfer_id"), transferId},
                           {QStringLiteral("simulated"), true}});
        });
        return requestId;
    }
    QJsonArray paths;
    QStringList names;
    QStringList sizes;
    for (const auto &file : files) {
        paths.append(file);
        const QFileInfo info(file);
        names.append(info.fileName());
        sizes.append(info.exists() && info.isFile() && info.size() >= 0
                         ? QString::number(info.size()) : QString{});
    }
    const QString requestId = enqueueCommand({{QStringLiteral("command"), QStringLiteral("send")},
                                              {QStringLiteral("peer_id"), peerId},
                                              {QStringLiteral("files"), paths}});
    if (!requestId.isEmpty()) {
        m_pendingSendDetails.insert(requestId,
                                    {{QStringLiteral("device"), deviceNameForPeer(peerId)},
                                     {QStringLiteral("files"), names},
                                     {QStringLiteral("sizes"), sizes}});
    }
    return requestId;
}

void OwlyController::acceptTransfer(const QString &transferId)
{
    if (m_mockMode) {
        if (transferState(transferId) != QStringLiteral("waiting"))
            return;
        handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.response")},
                       {QStringLiteral("transfer_id"), transferId},
                       {QStringLiteral("accepted"), true},
                       {QStringLiteral("simulated"), true}});
        QTimer::singleShot(500, this, [this, transferId] {
            if (transferState(transferId) != QStringLiteral("accepted"))
                return;
            handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.completed")},
                           {QStringLiteral("transfer_id"), transferId},
                           {QStringLiteral("files"), QJsonArray{}},
                           {QStringLiteral("simulated"), true}});
        });
        return;
    }
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("accept")},
                    {QStringLiteral("transfer_id"), transferId}});
}

void OwlyController::declineTransfer(const QString &transferId)
{
    if (m_mockMode) {
        if (transferState(transferId) != QStringLiteral("waiting"))
            return;
        handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.response")},
                       {QStringLiteral("transfer_id"), transferId},
                       {QStringLiteral("accepted"), false},
                       {QStringLiteral("simulated"), true}});
        return;
    }
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("decline")},
                    {QStringLiteral("transfer_id"), transferId}});
}

void OwlyController::cancelTransfer(const QString &transferId)
{
    if (m_mockMode) {
        if (!activeTransferStatus(transferState(transferId)))
            return;
        handleMessage({{QStringLiteral("event"), QStringLiteral("transfer.cancelled")},
                       {QStringLiteral("transfer_id"), transferId},
                       {QStringLiteral("simulated"), true}});
        return;
    }
    if (activeTransferStatus(transferState(transferId)))
        updateTransfer(transferId, {{QStringLiteral("stage"), QStringLiteral("cancelling")}});
    enqueueCommand({{QStringLiteral("command"), QStringLiteral("cancel")},
                    {QStringLiteral("transfer_id"), transferId}});
}

qint64 OwlyController::localFileSize(const QString &path) const
{
    if (m_mockMode || path.isEmpty())
        return -1;
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.isSymLink())
        return -1;
    return info.size();
}

void OwlyController::shutdown()
{
    if (m_mockMode) {
        stopRadio();
        return;
    }
    if (m_process.state() == QProcess::NotRunning)
        return;
    m_shutdownRequested = true;
    m_commands.clear();
    if (m_backendReady && m_process.state() == QProcess::Running) {
        m_commands.enqueue(QJsonObject{{QStringLiteral("command"), QStringLiteral("stop")},
                                      {QStringLiteral("request_id"), QStringLiteral("shutdown")}});
        m_closeWhenFlushed = true;
        flushCommands();
    } else {
        // Before the handshake the helper has not acquired a lease. EOF still
        // makes it run its normal cleanup path without sending an unframed command.
        m_pendingCommandBytes.clear();
        m_process.closeWriteChannel();
    }
}

QString OwlyController::sessionDiagnostics() const
{
    const auto flag = [this](bool value) { return value ? tr("yes") : tr("no"); };
    QStringList lines;
    if (m_mockMode)
        lines << tr("Simulated session");
    lines << tr("Backend version: %1").arg(m_backendVersion.isEmpty() ? tr("unknown") : m_backendVersion)
          << tr("Owly library version: %1").arg(m_owlyVersion.isEmpty() ? tr("unknown") : m_owlyVersion)
          << tr("Backend connected: %1").arg(flag(m_backendReady))
          << tr("Radio lease held: %1").arg(flag(m_leaseOwned))
          << tr("Receiver listening: %1").arg(flag(m_receiverActive))
          << tr("mDNS registered: %1").arg(flag(m_mdnsRegistered))
          << tr("Discovery running: %1").arg(flag(m_discovering));
    lines.append(m_sessionEvents);
    return lines.join(QLatin1Char('\n'));
}

void OwlyController::recordSessionEvent(const QString &description)
{
    // Only caller-supplied, fixed descriptions enter this shareable report.
    // Raw helper errors can contain private paths, addresses or device names.
    const QString time = QDateTime::currentDateTimeUtc().toString(QStringLiteral("HH:mm:ss 'UTC'"));
    m_sessionEvents.append(time + QLatin1Char(' ') + description);
    if (m_sessionEvents.size() > 24)
        m_sessionEvents.removeFirst();
    Q_EMIT sessionDiagnosticsChanged();
}

void OwlyController::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    Q_EMIT errorChanged();
}

void OwlyController::setBackendReady(bool ready)
{
    if (m_backendReady == ready)
        return;
    m_backendReady = ready;
    Q_EMIT backendReadyChanged();
}

void OwlyController::setRadioActive(bool active)
{
    if (m_radioActive == active)
        return;
    m_radioActive = active;
    Q_EMIT radioActiveChanged();
    if (!active)
        clearVisibilityDeadline();
}

qint64 OwlyController::visibilityRemainingSeconds() const
{
    if (!m_radioActive || m_visibilityDeadlineMilliseconds <= 0)
        return 0;
    const qint64 remaining = m_visibilityDeadlineMilliseconds - monotonicNowMilliseconds();
    return remaining <= 0 ? 0 : (remaining + 999) / 1000;
}

qint64 OwlyController::monotonicNowMilliseconds() const
{
    if (m_testClock)
        return m_testClock();
#ifdef Q_OS_LINUX
    timespec time{};
    if (::clock_gettime(CLOCK_BOOTTIME, &time) == 0)
        return static_cast<qint64>(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
#endif
    return m_fallbackClock.elapsed();
}

void OwlyController::setClockForTesting(std::function<qint64()> clock)
{
    m_testClock = std::move(clock);
}

void OwlyController::resetVisibilityDeadline()
{
    const qint64 oldRemaining = m_lastVisibilityRemainingSeconds;
    if (!m_radioActive || m_visibilityDurationSeconds == 0) {
        m_visibilityDeadlineMilliseconds = 0;
        m_visibilityTimer.stop();
    } else {
        m_visibilityDeadlineMilliseconds = monotonicNowMilliseconds()
            + static_cast<qint64>(m_visibilityDurationSeconds) * 1000;
        m_visibilityTimer.start();
    }
    m_lastVisibilityRemainingSeconds = visibilityRemainingSeconds();
    if (oldRemaining != m_lastVisibilityRemainingSeconds)
        Q_EMIT visibilityRemainingSecondsChanged();
}

void OwlyController::clearVisibilityDeadline()
{
    const qint64 oldRemaining = m_lastVisibilityRemainingSeconds;
    m_visibilityDeadlineMilliseconds = 0;
    m_visibilityTimer.stop();
    m_lastVisibilityRemainingSeconds = 0;
    if (oldRemaining != 0)
        Q_EMIT visibilityRemainingSecondsChanged();
}

void OwlyController::updateVisibilityCountdown()
{
    if (!m_radioActive || m_visibilityDeadlineMilliseconds <= 0) {
        clearVisibilityDeadline();
        return;
    }
    if (monotonicNowMilliseconds() >= m_visibilityDeadlineMilliseconds) {
        clearVisibilityDeadline();
        stopRadio();
        return;
    }
    const qint64 remaining = visibilityRemainingSeconds();
    if (remaining != m_lastVisibilityRemainingSeconds) {
        m_lastVisibilityRemainingSeconds = remaining;
        Q_EMIT visibilityRemainingSecondsChanged();
    }
}

void OwlyController::setRadioStarting(bool starting)
{
    if (m_radioStarting == starting)
        return;
    m_radioStarting = starting;
    Q_EMIT radioStartingChanged();
}

void OwlyController::setConfirmationRequired(bool required)
{
    if (m_confirmationRequired == required)
        return;
    m_confirmationRequired = required;
    Q_EMIT confirmationRequiredChanged();
}

void OwlyController::setDiscovering(bool discovering)
{
    if (m_discovering == discovering)
        return;
    m_discovering = discovering;
    Q_EMIT discoveringChanged();
}

void OwlyController::updateTransfer(const QString &id, const QVariantMap &changes)
{
    if (id.isEmpty())
        return;
    auto list = m_transfers;
    const auto existing = std::find_if(list.begin(), list.end(), [&id](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("transfer_id")).toString() == id;
    });
    if (existing == list.end()) {
        QVariantMap transfer = changes;
        transfer.insert(QStringLiteral("transfer_id"), id);
        list.append(transfer);
    } else {
        QVariantMap transfer = existing->toMap();
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            transfer.insert(it.key(), it.value());
        *existing = transfer;
    }
    m_transfers = list;
    Q_EMIT transfersChanged();
}

void OwlyController::removeTransfer(const QString &id)
{
    auto list = m_transfers;
    list.erase(std::remove_if(list.begin(), list.end(), [&id](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("transfer_id")).toString() == id;
    }), list.end());
    m_transfers = list;
    Q_EMIT transfersChanged();
}

#include "backend.h"
#include "backend/owlycontroller.h"
#include "platform/notifications.h"
#include "platform/autostart.h"
#include "platform/singleinstance.h"
#include "platform/systemtray.h"

#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QEvent>
#include <QApplication>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QVariantList>
#include <QQmlContext>
#include <QQmlApplicationEngine>
#include <QLocale>
#include <QTranslator>
#include <QStandardPaths>
#include <QDebug>
#include <QWindow>

namespace {
class MinimizeToTrayFilter final : public QObject
{
public:
    MinimizeToTrayFilter(OwlyController *controller, KDrop::Platform::SystemTray *tray)
        : m_controller(controller), m_tray(tray) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched);
        if (event->type() == QEvent::Close) {
            if (m_controller && m_tray && m_controller->minimizeToTray() && m_tray->available()) {
                if (auto *window = qobject_cast<QWindow *>(watched))
                    window->hide();
                return true;
            }
            QCoreApplication::quit();
        }
        return false;
    }

private:
    OwlyController *m_controller;
    KDrop::Platform::SystemTray *m_tray;
};
}

namespace {
constexpr qsizetype MaxSelectedFiles = 128;
constexpr qsizetype MaxForwardedRequestBytes = 1024 * 1024;

bool validateSelectedFiles(const QStringList &arguments, QStringList *canonicalPaths, QList<QUrl> *urls)
{
    if (arguments.isEmpty() || arguments.size() > MaxSelectedFiles)
        return false;

    QStringList paths;
    QList<QUrl> fileUrls;
    qsizetype serializedBudget = 32;
    for (const QString &argument : arguments) {
        const QFileInfo info(argument);
        if (!info.exists() || !info.isFile() || info.isSymLink() || !info.isReadable())
            return false;
        const QString path = info.canonicalFilePath();
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return false;

        const QUrl url = QUrl::fromLocalFile(path);
        const qsizetype encodedSize = url.toString(QUrl::FullyEncoded).toUtf8().size();
        serializedBudget += encodedSize + 4; // JSON quotes, comma, and escaping overhead.
        if (serializedBudget > MaxForwardedRequestBytes)
            return false;
        paths.append(path);
        fileUrls.append(url);
    }
    *canonicalPaths = paths;
    *urls = fileUrls;
    return true;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("KDrop"));
    QApplication::setOrganizationName(QStringLiteral("EmkaczLabs"));
    QApplication::setOrganizationDomain(QStringLiteral("github.com"));
    QApplication::setQuitOnLastWindowClosed(false);

    QTranslator translator;
    const QString localeName = QLocale::system().name();
    const QString language = localeName.section(QLatin1Char('_'), 0, 0);
    const QStringList translationCandidates = {
        QStringLiteral(":/i18n/kdrop_%1.qm").arg(localeName),
        QStringLiteral(":/i18n/kdrop_%1.qm").arg(language),
        QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                               QStringLiteral("locale/%1/LC_MESSAGES/kdrop.qm").arg(language))
    };
    for (const QString &candidate : translationCandidates) {
        if (!candidate.isEmpty() && translator.load(candidate)) {
            app.installTranslator(&translator);
            break;
        }
    }

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption mockOption(QStringLiteral("mock"), QObject::tr("Use deterministic mock diagnostics without accessing hardware."));
    QCommandLineOption sendOption(QStringLiteral("send"), QObject::tr("Choose a recipient for the selected local files."));
    QCommandLineOption backgroundOption(QStringLiteral("background"), QObject::tr("Start minimized to the system tray."));
    parser.addOption(mockOption);
    parser.addOption(sendOption);
    parser.addOption(backgroundOption);
    parser.addPositionalArgument(QStringLiteral("files"), QObject::tr("Local files to select for sending."), QStringLiteral("[files…]"));
    parser.process(app);

    QStringList initialPaths;
    QList<QUrl> initialUrls;
    const QStringList positionalArguments = parser.positionalArguments();
    if (parser.isSet(sendOption)) {
        if (!validateSelectedFiles(positionalArguments, &initialPaths, &initialUrls)) {
            qWarning() << "--send requires 1–128 existing, readable, regular local files within the IPC size limit.";
            return EXIT_FAILURE;
        }
    } else if (!positionalArguments.isEmpty()) {
        qWarning() << "File arguments require the --send option.";
        return EXIT_FAILURE;
    }

    KDrop::Platform::SingleInstance singleInstance;
    const auto instanceResult = singleInstance.startOrForward(initialUrls);
    if (instanceResult == KDrop::Platform::SingleInstance::StartResult::ExistingInstance)
        return EXIT_SUCCESS;
    if (instanceResult == KDrop::Platform::SingleInstance::StartResult::Failed) {
        qWarning() << "KDrop single-instance setup failed; refusing to start a second instance.";
        return EXIT_FAILURE;
    }

    Backend backend(parser.isSet(mockOption));
    OwlyController controller(parser.isSet(mockOption));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app,
                     [](const QList<QQmlError> &warnings) {
        for (const auto &warning : warnings)
            qWarning().noquote() << warning.toString();
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.loadFromModule("com.github.EmkaczLabs.KDrop", "Main");
    if (engine.rootObjects().isEmpty())
        return EXIT_FAILURE;

    QObject *rootObject = engine.rootObjects().constFirst();
    auto *window = qobject_cast<QWindow *>(rootObject);
    const QPointer<QObject> rootGuard(rootObject);
    const auto publishPendingFiles = [rootGuard](const QStringList &paths) {
        if (!rootGuard || rootGuard->metaObject()->indexOfProperty("pendingFilePaths") < 0)
            return false;
        QVariantList values;
        values.reserve(paths.size());
        for (const QString &path : paths)
            values.append(path);
        return rootGuard->setProperty("pendingFilePaths", values);
    };
    if (!initialPaths.isEmpty() && !publishPendingFiles(initialPaths)) {
        qWarning() << "This KDrop UI does not support pending file selections yet.";
        return EXIT_FAILURE;
    }

    KDrop::Platform::SystemTray tray(window);
    KDrop::Platform::Notifications notifications;
    notifications.setEnabled(controller.notificationsEnabled());
    tray.setVisibilityDuration(controller.visibilityDurationSeconds());
    tray.setMockMode(controller.mockMode());
    tray.setRadioActive(controller.radioActive());
    tray.setStarting(controller.radioStarting());
    tray.setDiscovering(controller.discovering());
    tray.setError(controller.error());
    auto *closeFilter = new MinimizeToTrayFilter(&controller, &tray);
    closeFilter->setParent(&app);
    if (window)
        window->installEventFilter(closeFilter);
    QObject::connect(&controller, &OwlyController::notificationsEnabledChanged,
                     &notifications, [&controller, &notifications] {
        notifications.setEnabled(controller.notificationsEnabled());
    });
    QObject::connect(&controller, &OwlyController::autostartEnabledChanged,
                     &tray, [&controller, &tray] {
        QString error;
        if (!KDrop::Platform::Autostart::setEnabled(controller.autostartEnabled(), &error)) {
            controller.setAutostartEnabled(false);
            tray.setError(error);
            return;
        }
        tray.setError({});
    });
    {
        QString error;
        if (!KDrop::Platform::Autostart::setEnabled(controller.autostartEnabled(), &error)) {
            if (controller.autostartEnabled())
                controller.setAutostartEnabled(false);
            tray.setError(error);
        }
    }
    QSet<QString> pendingOfferIds;
    const auto presentWindow = [window] {
        if (window) {
            window->show();
            window->raise();
            window->requestActivate();
        }
    };
    const bool mockMode = parser.isSet(mockOption);

    QObject::connect(&singleInstance, &KDrop::Platform::SingleInstance::openFilesRequested,
                     &app, [publishPendingFiles, window](const QList<QUrl> &urls) {
        if (urls.isEmpty() || urls.size() > MaxSelectedFiles)
            return;
        QStringList arguments;
        arguments.reserve(urls.size());
        for (const QUrl &url : urls) {
            if (!url.isLocalFile() || (!url.host().isEmpty() && url.host() != QStringLiteral("localhost")))
                return;
            arguments.append(url.toLocalFile());
        }
        QStringList paths;
        QList<QUrl> checkedUrls;
        if (!validateSelectedFiles(arguments, &paths, &checkedUrls))
            return;
        if (!publishPendingFiles(paths)) {
            qWarning() << "This KDrop UI does not support pending file selections yet.";
            return;
        }
        if (window) {
            window->show();
            window->raise();
            window->requestActivate();
        }
    });

    QObject::connect(&controller, &OwlyController::incomingOffer, &notifications,
                     [&notifications, &tray, &pendingOfferIds, mockMode](const QString &id, const QString &sender,
                                                                const QStringList &names, const QStringList &sizes) {
        if (id.isEmpty() || (pendingOfferIds.size() >= 128 && !pendingOfferIds.contains(id)))
            return;
        KDrop::Platform::IncomingOffer offer;
        offer.requestId = id;
        offer.senderName = mockMode ? QObject::tr("Mock device: %1").arg(sender) : sender;
        offer.fileNames = names;
        offer.fileSizes = sizes;
        pendingOfferIds.insert(id);
        tray.setPendingOffer(true);
        notifications.showIncomingOffer(offer);
    });
    QObject::connect(&notifications, &KDrop::Platform::Notifications::acceptRequested,
                     &controller, &OwlyController::acceptTransfer);
    QObject::connect(&notifications, &KDrop::Platform::Notifications::declineRequested,
                     &controller, &OwlyController::declineTransfer);
    const auto clearPendingOffer = [&notifications, &tray, &pendingOfferIds](const QString &id) {
        notifications.dismissIncomingOffer(id);
        pendingOfferIds.remove(id);
        tray.setPendingOffer(!pendingOfferIds.isEmpty());
    };
    QObject::connect(&controller, &OwlyController::backendEvent, &app,
                     [&clearPendingOffer](const QVariantMap &event) {
        const QString name = event.value(QStringLiteral("event")).toString();
        if (name == QStringLiteral("transfer.withdrawn") || name == QStringLiteral("transfer.response")
            || name == QStringLiteral("transfer.completed") || name == QStringLiteral("transfer.failed")
            || name == QStringLiteral("transfer.declined_or_timed_out")
            || name == QStringLiteral("transfer.cancelled")) {
            clearPendingOffer(event.value(QStringLiteral("transfer_id")).toString());
        }
    });
    QObject::connect(&controller, &OwlyController::transferCompleted, &notifications,
                     [&notifications, &controller, &clearPendingOffer, &tray](const QString &id,
                                                                       const QStringList &paths,
                                                                       const QStringList &urls) {
        clearPendingOffer(id);
        tray.setError({});
        if (paths.isEmpty())
            return;
        QStringList names;
        for (const auto &path : paths)
            names.append(QFileInfo(path).fileName());
        notifications.showTransferComplete(names, paths, controller.destination());
        Q_UNUSED(urls);
    });
    QObject::connect(&controller, &OwlyController::transferFailed, &notifications,
                     [&notifications](const QString &id, const QString &message) {
        if (!id.isEmpty())
            notifications.showTransferFailure(message);
    });
    QObject::connect(&controller, &OwlyController::transferFailed, &tray,
                     [&tray](const QString &, const QString &message) { tray.setError(message); });
    QObject::connect(&notifications, &KDrop::Platform::Notifications::openReceivedFileRequested,
                     &app, [&controller](const QStringList &paths) {
        const QString destination = QDir(controller.destination()).canonicalPath();
        if (destination.isEmpty())
            return;
        const QString prefix = destination + QDir::separator();
        for (const auto &path : paths) {
            const QFileInfo info(path);
            const QString canonical = info.canonicalFilePath();
            if (!info.isFile() || info.isSymLink() || canonical.isEmpty() || !canonical.startsWith(prefix))
                continue;
            QDesktopServices::openUrl(QUrl::fromLocalFile(canonical));
        }
    });
    QObject::connect(&controller, &OwlyController::openReceivedFileRequested,
                     &app, [&controller](const QString &path) {
        const QString destination = QDir(controller.destination()).canonicalPath();
        if (destination.isEmpty())
            return;
        const QString canonical = QFileInfo(path).canonicalFilePath();
        const QFileInfo info(path);
        if (info.isFile() && !info.isSymLink() && !canonical.isEmpty()
            && canonical.startsWith(destination + QDir::separator())) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(canonical));
        }
    });
    QObject::connect(&notifications, &KDrop::Platform::Notifications::openDestinationRequested,
                     &app, [&controller](const QString &path) {
        const QString configured = QDir(controller.destination()).canonicalPath();
        const QString selected = QDir(path).canonicalPath();
        if (!configured.isEmpty() && selected == configured)
            QDesktopServices::openUrl(QUrl::fromLocalFile(configured));
    });
    QObject::connect(&controller, &OwlyController::openReceiveFolderRequested,
                     &app, [&controller] {
        const QString configured = QDir(controller.destination()).canonicalPath();
        if (!configured.isEmpty() && QFileInfo(configured).isDir())
            QDesktopServices::openUrl(QUrl::fromLocalFile(configured));
    });
    QObject::connect(&controller, &OwlyController::radioActiveChanged, &tray,
                     [&controller, &tray] { tray.setReceiving(controller.radioActive()); });
    QObject::connect(&controller, &OwlyController::radioStartingChanged, &tray,
                     [&controller, &tray] { tray.setStarting(controller.radioStarting()); });
    QObject::connect(&controller, &OwlyController::discoveringChanged, &tray,
                     [&controller, &tray] { tray.setDiscovering(controller.discovering()); });
    QObject::connect(&controller, &OwlyController::errorChanged, &tray,
                     [&controller, &tray] { tray.setError(controller.error()); });
    QObject::connect(&controller, &OwlyController::transfersChanged, &tray,
                     [&controller, &tray] {
        bool sending = false;
        for (const QVariant &entry : controller.transfers()) {
            const QVariantMap transfer = entry.toMap();
            if (transfer.value(QStringLiteral("direction")).toString() == QStringLiteral("outgoing")) {
                const QString state = transfer.value(QStringLiteral("state")).toString();
                sending = state == QStringLiteral("sending") || state == QStringLiteral("transferring");
                if (sending)
                    break;
            }
        }
        tray.setSending(sending);
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &controller, &OwlyController::shutdown);
    QObject::connect(&tray, &KDrop::Platform::SystemTray::openRequested, &app, presentWindow);
    QObject::connect(&tray, &KDrop::Platform::SystemTray::toggleRadioRequested,
                     &controller, [&controller, window] {
        if (controller.radioActive())
            controller.stopRadio();
        else {
            // The UI owns any additional exclusive/unknown-mode consent.
            // Present it before requesting start; never bypass confirmation.
            if (window) {
                window->show();
                window->raise();
                window->requestActivate();
            }
            controller.startRadio(controller.destination());
        }
    });
    QObject::connect(&tray, &KDrop::Platform::SystemTray::visibilityDurationRequested,
                     &controller, &OwlyController::setVisibilityDurationSeconds);
    QObject::connect(&controller, &OwlyController::visibilityDurationSecondsChanged,
                     &tray, [&controller, &tray] { tray.setVisibilityDuration(controller.visibilityDurationSeconds()); });
    QObject::connect(&tray, &KDrop::Platform::SystemTray::sendFilesRequested,
                     &app, [publishPendingFiles, presentWindow] {
        const QStringList selected = QFileDialog::getOpenFileNames(nullptr, QObject::tr("Select files to send"));
        if (selected.isEmpty())
            return;
        QStringList paths;
        QList<QUrl> urls;
        if (validateSelectedFiles(selected, &paths, &urls) && publishPendingFiles(paths))
            presentWindow();
    });
    QObject::connect(&tray, &KDrop::Platform::SystemTray::openReceiveFolderRequested,
                     &controller, &OwlyController::requestOpenReceiveFolder);
    QObject::connect(&tray, &KDrop::Platform::SystemTray::settingsRequested,
                     &tray, presentWindow);
    QObject::connect(&tray, &KDrop::Platform::SystemTray::quitRequested, &app, &QCoreApplication::quit);
    QObject::connect(&singleInstance, &KDrop::Platform::SingleInstance::activationRequested,
                     &tray, &KDrop::Platform::SystemTray::openRequested);
    if (parser.isSet(backgroundOption) && controller.minimizeToTray() && tray.available() && window)
        window->hide();
    return app.exec();
}

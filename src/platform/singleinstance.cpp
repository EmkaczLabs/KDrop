#include "singleinstance.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace KDrop::Platform {
namespace {
constexpr qsizetype MaxCommandBytes = 1024 * 1024;
constexpr qsizetype MaxFiles = 128;

QString privateRuntimeDirectory()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (directory.isEmpty())
        directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory))
        return {};
    return directory;
}

bool isLocalFileUrl(const QUrl &url)
{
    return url.isLocalFile() && (url.host().isEmpty() || url.host() == u"localhost"_s)
        && url.userInfo().isEmpty() && url.port(-1) == -1 && !url.hasQuery() && !url.hasFragment()
        && QDir::isAbsolutePath(url.toLocalFile());
}

QString lockFilePath()
{
    const QString directory = privateRuntimeDirectory();
    return directory.isEmpty() ? QString{} : directory + u"/kdrop-single-instance.lock"_s;
}
}

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent)
    , m_lock(lockFilePath())
{
    connect(&m_server, &QLocalServer::newConnection, this, &SingleInstance::acceptConnections);
}

QString SingleInstance::serverName()
{
    // An absolute path keeps the endpoint inside the per-user runtime directory
    // instead of Qt's shared temporary directory.
    const QString directory = privateRuntimeDirectory();
    return directory.isEmpty() ? QString{} : directory + u"/com.github.EmkaczLabs.KDrop-v1.sock"_s;
}

SingleInstance::StartResult SingleInstance::startOrForward(const QList<QUrl> &files)
{
    if (m_lock.fileName().isEmpty()) {
        Q_EMIT serverError(tr("Could not find a private runtime directory for single-instance IPC."));
        return StartResult::Failed;
    }
    if (!m_lock.tryLock(0)) {
        if (forward(files))
            return StartResult::ExistingInstance;
        Q_EMIT serverError(tr("KDrop is already running, but its local IPC endpoint did not accept the request."));
        return StartResult::Failed;
    }
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (m_server.listen(serverName())) {
        return StartResult::PrimaryInstance;
    }
    m_lock.unlock();
    Q_EMIT serverError(m_server.errorString());
    return StartResult::Failed;
}

bool SingleInstance::forward(const QList<QUrl> &files)
{
    if (files.size() > MaxFiles)
        return false;
    QJsonObject command;
    if (files.isEmpty()) {
        command.insert(u"command"_s, u"show"_s);
    } else {
        QJsonArray urls;
        for (const QUrl &url : files) {
            if (!isLocalFileUrl(url))
                return false;
            const QString encoded = url.toString(QUrl::FullyEncoded);
            if (encoded.toUtf8().size() > MaxCommandBytes / MaxFiles)
                return false;
            urls.append(encoded);
        }
        command.insert(u"command"_s, u"files"_s);
        command.insert(u"urls"_s, urls);
    }

    QLocalSocket socket;
    socket.connectToServer(serverName(), QIODevice::WriteOnly);
    if (!socket.waitForConnected(1000))
        return false;
    const QByteArray bytes = QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
    if (bytes.size() > MaxCommandBytes || socket.write(bytes) != bytes.size())
        return false;
    if (!socket.waitForBytesWritten(1000))
        return false;
    socket.disconnectFromServer();
    return true;
}

void SingleInstance::acceptConnections()
{
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        m_buffers.insert(socket, {});
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { readCommand(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
        if (socket->bytesAvailable() > 0)
            readCommand(socket);
    }
}

void SingleInstance::readCommand(QLocalSocket *socket)
{
    if (!socket || !m_buffers.contains(socket)) {
        if (socket)
            socket->abort();
        return;
    }
    QByteArray &buffer = m_buffers[socket];
    buffer.append(socket->readAll());
    if (buffer.size() > MaxCommandBytes) {
        socket->abort();
        return;
    }
    const qsizetype newline = buffer.indexOf('\n');
    if (newline < 0) {
        return;
    }
    if (newline + 1 != buffer.size()) {
        socket->abort();
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(buffer.first(newline));
    if (!doc.isObject()) {
        socket->abort();
        return;
    }
    const QJsonObject object = doc.object();
    const QString command = object.value(u"command"_s).toString();
    if (command == u"show"_s) {
        Q_EMIT activationRequested();
        return;
    }
    if (command != u"files"_s || !object.value(u"urls"_s).isArray()) {
        socket->abort();
        return;
    }
    const QJsonArray encodedUrls = object.value(u"urls"_s).toArray();
    if (encodedUrls.isEmpty() || encodedUrls.size() > MaxFiles) {
        socket->abort();
        return;
    }
    QList<QUrl> urls;
    for (const QJsonValue &value : encodedUrls) {
        if (!value.isString()) {
            socket->abort();
            return;
        }
        const QUrl url(value.toString(), QUrl::StrictMode);
        if (!isLocalFileUrl(url)) {
            socket->abort();
            return;
        }
        urls.append(url);
    }
    Q_EMIT openFilesRequested(urls);
}

} // namespace KDrop::Platform

#pragma once

#include <QObject>
#include <QHash>
#include <QLockFile>
#include <QLocalServer>
#include <QUrl>

class QLocalSocket;

namespace KDrop::Platform {

/** A bounded, same-user local IPC endpoint for activation and file-open intents.
 * It never invokes a shell and accepts only show/files JSON commands.
 */
class SingleInstance final : public QObject
{
    Q_OBJECT
public:
    enum class StartResult { PrimaryInstance, ExistingInstance, Failed };
    Q_ENUM(StartResult)

    explicit SingleInstance(QObject *parent = nullptr);
    StartResult startOrForward(const QList<QUrl> &files = {});

    static QString serverName();
    static bool forward(const QList<QUrl> &files = {});

Q_SIGNALS:
    void activationRequested();
    void openFilesRequested(const QList<QUrl> &files);
    void serverError(const QString &message);

private:
    void acceptConnections();
    void readCommand(QLocalSocket *socket);
    QLockFile m_lock;
    QLocalServer m_server;
    QHash<QLocalSocket *, QByteArray> m_buffers;
};

} // namespace KDrop::Platform

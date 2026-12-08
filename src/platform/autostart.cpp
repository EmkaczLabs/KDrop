#include "autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace KDrop::Platform {
namespace {
QString desktopExecQuoted(const QString &value)
{
    QString escaped;
    escaped.reserve(value.size() + 2);
    escaped.append(u'"');
    for (const QChar ch : value) {
        if (ch == u'%' ) {
            escaped.append(u"%%"_s);
        } else {
            if (ch == u'\\' || ch == u'"' || ch == u'`' || ch == u'$')
                escaped.append(u'\\');
            escaped.append(ch);
        }
    }
    escaped.append(u'"');
    return escaped;
}
}

QString Autostart::entryPath()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return config.isEmpty() ? QString{} : config + u"/autostart/kdrop.desktop"_s;
}

bool Autostart::setEnabled(bool enabled, QString *error)
{
    const QString path = entryPath();
    if (path.isEmpty()) {
        if (error)
            *error = QObject::tr("Could not locate the user configuration directory.");
        return false;
    }

    const QString configDirectory = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QFileInfo configInfo(configDirectory);
    if (configInfo.isSymLink() || (configInfo.exists() && !configInfo.isDir())) {
        if (error)
            *error = QObject::tr("The user configuration path is not a regular directory.");
        return false;
    }
#ifdef Q_OS_UNIX
    if (configInfo.exists() && configInfo.ownerId() != static_cast<uint>(::getuid())) {
        if (error)
            *error = QObject::tr("The user configuration directory has an unexpected owner.");
        return false;
    }
#endif

    const QString directory = QFileInfo(path).absolutePath();
    const QFileInfo directoryInfo(directory);
    if (directoryInfo.isSymLink() || (directoryInfo.exists() && !directoryInfo.isDir())) {
        if (error)
            *error = QObject::tr("The autostart directory is not a regular directory.");
        return false;
    }
#ifdef Q_OS_UNIX
    if (directoryInfo.exists() && directoryInfo.ownerId() != static_cast<uint>(::getuid())) {
        if (error)
            *error = QObject::tr("The autostart directory has an unexpected owner.");
        return false;
    }
#endif

    const QFileInfo existing(path);
    if (existing.isSymLink() || (existing.exists() && !existing.isFile())) {
        if (error)
            *error = QObject::tr("The autostart entry path is not a regular file.");
        return false;
    }
    constexpr auto ownershipMarker = "X-KDrop-Managed=true";
    constexpr qint64 maxExistingEntryBytes = 64 * 1024;
    bool isManagedEntry = false;
    if (existing.exists()) {
        QFile current(path);
        if (current.open(QIODevice::ReadOnly)) {
            if (current.size() > maxExistingEntryBytes) {
                if (error)
                    *error = QObject::tr("The existing autostart entry exceeds the supported size.");
                return false;
            }
            isManagedEntry = current.read(maxExistingEntryBytes + 1).contains(ownershipMarker);
        }
        if (enabled && !isManagedEntry) {
            if (error)
                *error = QObject::tr("A different autostart entry already uses KDrop's entry path.");
            return false;
        }
    }
    if (!enabled) {
        if (!existing.exists() || !isManagedEntry || QFile::remove(path))
            return true;
        if (error)
            *error = QObject::tr("Could not remove the autostart entry.");
        return false;
    }

    if (!QDir().mkpath(directory) || !QFile::setPermissions(directory,
            QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        if (error)
            *error = QObject::tr("Could not create a private autostart directory.");
        return false;
    }

    const QString executable = QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath();
    if (executable.isEmpty()) {
        if (error)
            *error = QObject::tr("Could not locate the KDrop executable.");
        return false;
    }
    const QByteArray contents = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=KDrop\n"
        "Comment=Start KDrop in the background\n"
        "Exec=%1 --background\n"
        "Icon=kdrop\n"
        "X-KDrop-Managed=true\n"
        "Terminal=false\n"
        "NoDisplay=true\n"
        "X-KDE-autostart-phase=2\n").arg(desktopExecQuoted(executable)).toUtf8();

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
        if (error)
            *error = QObject::tr("Could not write the autostart entry atomically.");
        return false;
    }
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

} // namespace KDrop::Platform

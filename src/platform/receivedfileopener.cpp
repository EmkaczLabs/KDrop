#include "receivedfileopener.h"

#include <QDir>
#include <QFileInfo>

namespace KDrop::Platform {

QString containedReceivedFilePath(const QString &path, const QString &destination)
{
    const QString canonicalDestination = QDir(destination).canonicalPath();
    if (canonicalDestination.isEmpty())
        return {};

    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink())
        return {};

    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty())
        return {};

    const QString prefix = canonicalDestination.endsWith(QDir::separator())
        ? canonicalDestination : canonicalDestination + QDir::separator();
    return canonical.startsWith(prefix) ? canonical : QString{};
}

}

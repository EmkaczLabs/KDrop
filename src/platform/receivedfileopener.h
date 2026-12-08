#pragma once

#include <QString>

namespace KDrop::Platform {

// Returns the canonical path only for a regular, non-symlink file contained
// directly or indirectly beneath the configured receive directory.
QString containedReceivedFilePath(const QString &path, const QString &destination);

}

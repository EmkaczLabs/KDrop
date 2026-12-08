#pragma once

#include <QString>

namespace KDrop::Platform {

/** Installs or removes KDrop's per-user XDG autostart entry atomically. */
class Autostart final
{
public:
    static bool setEnabled(bool enabled, QString *error = nullptr);
    static QString entryPath();
};

} // namespace KDrop::Platform

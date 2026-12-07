#include "duo/core/platform/app_data_folder.h"

#include <QStandardPaths>

namespace duo::core::platform {

// One implementation for all three systems: Qt knows each system's per-user data folder.
QString appDataFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

} // namespace duo::core::platform

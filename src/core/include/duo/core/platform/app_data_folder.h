#pragma once

#include <QString>

namespace duo::core::platform {

// The per-user folder where DUO keeps its own data (the saved state, task 017). It may not
// exist yet. The application name must be set before this is called.
// Windows: %APPDATA%\DUO; macOS: ~/Library/Application Support/DUO; Linux:
// $XDG_DATA_HOME/DUO (usually ~/.local/share/DUO).
QString appDataFolder();

} // namespace duo::core::platform

#pragma once

#include <QString>

namespace duo::core::platform {

enum class PlatformOs {
    Windows,
    MacOS,
    Linux,
};

// The OS DUO was built for.
PlatformOs currentOs();

// "Windows", "macOS", "Linux": for developer messages, not UI.
QString osName(PlatformOs os);

} // namespace duo::core::platform

#pragma once

#include "duo/core/platform/known_folders.h"

namespace duo::core::platform {

// Known folders from QStandardPaths. Same code on every OS (Qt asks the OS: the shell's
// known folders on Windows, the XDG user dirs on Linux, the user's folders on macOS).
class QtKnownFoldersProvider final : public KnownFoldersProvider
{
public:
    KnownFolders knownFolders() override;
};

} // namespace duo::core::platform

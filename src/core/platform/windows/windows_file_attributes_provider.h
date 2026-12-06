#pragma once

#include "duo/core/platform/file_attributes_provider.h"

namespace duo::core::platform {

// Attributes from the Windows file attributes (hidden, read-only, system, archive)
// plus QFileInfo for symbolic links and junctions.
class WindowsFileAttributesProvider final : public FileAttributesProvider
{
public:
    std::optional<FileAttributes> attributes(const QString &path) override;
};

} // namespace duo::core::platform

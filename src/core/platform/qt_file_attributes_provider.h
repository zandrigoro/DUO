#pragma once

#include "duo/core/platform/file_attributes_provider.h"

namespace duo::core::platform {

// Attributes from QFileInfo, with Unix permissions. Used on Linux and macOS.
class QtFileAttributesProvider final : public FileAttributesProvider
{
public:
    std::optional<FileAttributes> attributes(const QString &path) override;
};

} // namespace duo::core::platform

#pragma once

#include <QFlags>

namespace duo::core {

// What a folder source allows. The pane asks, it never assumes.
enum class FolderCapability {
    Create = 0x1,
    Rename = 0x2,
    Delete = 0x4,
    Write = 0x8,
};
Q_DECLARE_FLAGS(FolderCapabilities, FolderCapability)
Q_DECLARE_OPERATORS_FOR_FLAGS(FolderCapabilities)

} // namespace duo::core

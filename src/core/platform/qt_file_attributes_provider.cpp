#include "qt_file_attributes_provider.h"

#include <QFileInfo>

namespace duo::core::platform {

std::optional<FileAttributes> QtFileAttributesProvider::attributes(const QString &path)
{
    const QFileInfo info(path);
    // exists() follows links; a broken link still exists as a link.
    if (!info.exists() && !info.isSymbolicLink())
        return std::nullopt;

    FileAttributes result;
    result.isDirectory = info.isDir();
    result.isHidden = info.isHidden(); // dot files, and the hidden flag on macOS
    result.isReadOnly = !info.isWritable();
    result.isSymbolicLink = info.isSymbolicLink(); // not a macOS Finder alias
    result.unixPermissions = info.permissions();
    return result;
}

} // namespace duo::core::platform

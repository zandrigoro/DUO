#include "windows_file_attributes_provider.h"

#include <QDir>
#include <QFileInfo>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace duo::core::platform {

std::optional<FileAttributes> WindowsFileAttributesProvider::attributes(const QString &path)
{
    const QString native = QDir::toNativeSeparators(path);
    // Does not follow a symbolic link: the attributes of the link itself.
    const DWORD flags = GetFileAttributesW(reinterpret_cast<const wchar_t *>(native.utf16()));
    if (flags == INVALID_FILE_ATTRIBUTES)
        return std::nullopt;

    const QFileInfo info(path);
    FileAttributes result;
    result.isDirectory = (flags & FILE_ATTRIBUTE_DIRECTORY) != 0;
    result.isHidden = (flags & FILE_ATTRIBUTE_HIDDEN) != 0;
    result.isReadOnly = (flags & FILE_ATTRIBUTE_READONLY) != 0;
    result.isSystem = (flags & FILE_ATTRIBUTE_SYSTEM) != 0;
    result.isArchive = (flags & FILE_ATTRIBUTE_ARCHIVE) != 0;
    result.isSymbolicLink = info.isSymbolicLink() || info.isJunction(); // not a .lnk shortcut
    return result;
}

} // namespace duo::core::platform

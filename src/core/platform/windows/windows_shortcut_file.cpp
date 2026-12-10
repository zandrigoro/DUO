#include "duo/core/platform/shortcut_file.h"

#include "windows_path.h"

#include <QTimeZone>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace duo::core::platform {

std::optional<ShortcutFile> shortcutFile(const QString &path)
{
    if (!path.endsWith(QLatin1String(".lnk"))) // as Qt knows them
        return std::nullopt;
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileExW(windowsPath(path).c_str(), FindExInfoBasic, &data,
                                         FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE)
        return std::nullopt;
    FindClose(find);
    // A folder or a link may have such a name too. A file in the cloud is a reparse point as well.
    const bool link = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                      && (data.dwReserved0 == IO_REPARSE_TAG_SYMLINK || data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
    if (link || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return std::nullopt;
    constexpr qint64 kEpochDifferenceMs = 11644473600000LL; // 1601-01-01 to 1970-01-01
    const qint64 ticks =
        (static_cast<qint64>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    return ShortcutFile{(static_cast<qint64>(data.nFileSizeHigh) << 32) | data.nFileSizeLow,
                        QDateTime::fromMSecsSinceEpoch(ticks / 10000 - kEpochDifferenceMs, QTimeZone::UTC)};
}

} // namespace duo::core::platform

#include "duo/core/platform/directory_lister.h"

#include <QDir>
#include <QTimeZone>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace duo::core::platform {

namespace {

// "C:\dir\*", with the "\\?\" prefix for long paths (over MAX_PATH).
std::wstring searchPattern(const QString &path)
{
    QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (!native.endsWith(QLatin1Char('\\')))
        native += QLatin1Char('\\');
    native += QLatin1Char('*');
    if (native.size() >= MAX_PATH && !native.startsWith(QLatin1String("\\\\?\\"))) {
        if (native.startsWith(QLatin1String("\\\\")))
            native = QLatin1String("\\\\?\\UNC\\") + native.mid(2);
        else
            native = QLatin1String("\\\\?\\") + native;
    }
    return native.toStdWString();
}

ListOutcome outcomeOf(DWORD error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_DIRECTORY:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_NETPATH:
        return ListOutcome::NotFound;
    case ERROR_ACCESS_DENIED:
        return ListOutcome::AccessDenied;
    case ERROR_NOT_READY:
        return ListOutcome::DeviceNotReady;
    default:
        return ListOutcome::IoError;
    }
}

bool isDotOrDotDot(const wchar_t *name)
{
    return name[0] == L'.' && (name[1] == L'\0' || (name[1] == L'.' && name[2] == L'\0'));
}

QDateTime fromFileTime(const FILETIME &time)
{
    const qint64 ticks = (static_cast<qint64>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    if (ticks == 0)
        return {};
    constexpr qint64 kEpochDifferenceMs = 11644473600000LL; // 1601-01-01 to 1970-01-01
    return QDateTime::fromMSecsSinceEpoch(ticks / 10000 - kEpochDifferenceMs, QTimeZone::UTC);
}

} // namespace

ListOutcome listDirectory(const QString &path, QList<FolderItem> &items, int batchSize,
                          const std::function<bool(qsizetype)> &onBatch)
{
    const std::wstring pattern = searchPattern(path);
    WIN32_FIND_DATAW data;
    // Basic info (no 8.3 short names) and large fetches: fewer calls into the file system.
    const HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data,
                                         FindExSearchNameMatch, nullptr,
                                         FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        // A drive root with no entries at all has nothing to match.
        return error == ERROR_FILE_NOT_FOUND ? ListOutcome::Done : outcomeOf(error);
    }

    ListOutcome outcome = ListOutcome::Done;
    do {
        if (isDotOrDotDot(data.cFileName))
            continue;
        const DWORD attributes = data.dwFileAttributes;
        FolderItem item;
        item.name = QString::fromWCharArray(data.cFileName);
        item.isFolder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        item.isHidden = (attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        // dwReserved0 holds the reparse tag when the entry is a reparse point.
        item.isSymbolicLink = (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0
                              && (data.dwReserved0 == IO_REPARSE_TAG_SYMLINK
                                  || data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        if (!item.isFolder)
            item.size = (static_cast<qint64>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        item.lastModifiedUtc = fromFileTime(data.ftLastWriteTime);
        item.createdUtc = fromFileTime(data.ftCreationTime);
        item.lastAccessUtc = fromFileTime(data.ftLastAccessTime);
        item.attributes.kind = ItemAttributes::Kind::Windows;
        item.attributes.bits = static_cast<quint16>(
            ((attributes & FILE_ATTRIBUTE_READONLY) ? ItemAttributes::ReadOnly : 0)
            | ((attributes & FILE_ATTRIBUTE_HIDDEN) ? ItemAttributes::Hidden : 0)
            | ((attributes & FILE_ATTRIBUTE_SYSTEM) ? ItemAttributes::System : 0)
            | ((attributes & FILE_ATTRIBUTE_ARCHIVE) ? ItemAttributes::Archive : 0));
        items.append(std::move(item));

        if (items.size() % batchSize == 0 && onBatch && onBatch(items.size())) {
            outcome = ListOutcome::Stopped;
            break;
        }
    } while (FindNextFileW(find, &data));

    if (outcome == ListOutcome::Done) {
        const DWORD error = GetLastError();
        if (error != ERROR_NO_MORE_FILES)
            outcome = outcomeOf(error);
    }
    FindClose(find);
    return outcome;
}

} // namespace duo::core::platform

#include "../transfer_os.h"

#include <QDir>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace duo::core::platform::transfer_os {

namespace {

std::wstring native(const QString &path)
{
    return QDir::toNativeSeparators(path).toStdWString();
}

void setDetail(QString *detail)
{
    if (detail)
        *detail = qt_error_string(static_cast<int>(GetLastError()));
}

constexpr DWORD kCopiedAttributes =
    FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE;

} // namespace

void copyAttributes(const QString &source, const QString &target)
{
    const DWORD from = GetFileAttributesW(native(source).c_str());
    if (from == INVALID_FILE_ATTRIBUTES)
        return;
    const std::wstring to = native(target);
    const DWORD current = GetFileAttributesW(to.c_str());
    if (current == INVALID_FILE_ATTRIBUTES)
        return;
    const DWORD wanted = (current & ~kCopiedAttributes) | (from & kCopiedAttributes);
    if (wanted != current)
        SetFileAttributesW(to.c_str(), wanted == 0 ? FILE_ATTRIBUTE_NORMAL : wanted);
}

void setFolderModificationTime(const QString &path, const QDateTime &time)
{
    if (!time.isValid())
        return;
    const HANDLE handle = CreateFileW(native(path).c_str(), FILE_WRITE_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return;
    // FILETIME: 100 ns intervals since 1601-01-01 UTC.
    constexpr qint64 kEpochDifferenceMs = 11644473600000LL;
    const qint64 ticks = (time.toMSecsSinceEpoch() + kEpochDifferenceMs) * 10000;
    FILETIME written;
    written.dwLowDateTime = static_cast<DWORD>(ticks & 0xFFFFFFFF);
    written.dwHighDateTime = static_cast<DWORD>(static_cast<quint64>(ticks) >> 32);
    SetFileTime(handle, nullptr, nullptr, &written);
    CloseHandle(handle);
}

bool createSymbolicLink(const QString &linkTarget, const QString &link, bool toFolder,
                        QString *detail)
{
    DWORD flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    if (toFolder)
        flags |= SYMBOLIC_LINK_FLAG_DIRECTORY;
    if (CreateSymbolicLinkW(native(link).c_str(), native(linkTarget).c_str(), flags))
        return true;
    setDetail(detail);
    return false;
}

bool replaceFile(const QString &from, const QString &to, QString *detail)
{
    // Fails on a read-only target, as it should: nothing read-only is replaced silently.
    if (MoveFileExW(native(from).c_str(), native(to).c_str(), MOVEFILE_REPLACE_EXISTING))
        return true;
    setDetail(detail);
    return false;
}

bool removeFile(const QString &path, QString *detail)
{
    const std::wstring name = native(path);
    const DWORD attributes = GetFileAttributesW(name.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(name.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    // A link to a folder is removed as a folder (the link only, never its target).
    const bool folderLink = attributes != INVALID_FILE_ATTRIBUTES
                            && (attributes & FILE_ATTRIBUTE_DIRECTORY);
    if (folderLink ? RemoveDirectoryW(name.c_str()) : DeleteFileW(name.c_str()))
        return true;
    setDetail(detail);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(name.c_str(), attributes);
    return false;
}

} // namespace duo::core::platform::transfer_os

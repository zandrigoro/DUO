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

struct CopyProgress
{
    const CopyBlockCallback *onBlock = nullptr;
    qint64 reported = 0;
    bool cancelled = false;
};

DWORD CALLBACK copyProgress(LARGE_INTEGER, LARGE_INTEGER transferred, LARGE_INTEGER,
                            LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID data)
{
    auto *progress = static_cast<CopyProgress *>(data);
    const qint64 now = transferred.QuadPart;
    const qint64 delta = now - progress->reported;
    if (delta <= 0)
        return PROGRESS_CONTINUE;
    progress->reported = now;
    if (*progress->onBlock && !(*progress->onBlock)(delta)) {
        progress->cancelled = true;
        return PROGRESS_CANCEL;
    }
    return PROGRESS_CONTINUE;
}

bool canOpenForReading(const std::wstring &path)
{
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(handle);
    return true;
}

} // namespace

std::optional<CopyResult> copyFileNative(const QString &source, const QString &target,
                                         const CopyBlockCallback &onBlock)
{
    const std::wstring from = native(source);
    const std::wstring to = native(target);
    CopyResult result;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &data)) {
        result.status = CopyStatus::ReadFailed;
        result.detail = qt_error_string(static_cast<int>(GetLastError()));
        return result;
    }
    result.sourceBytes = (static_cast<qint64>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;

    CopyProgress progress;
    progress.onBlock = &onBlock;
    BOOL cancelFlag = FALSE;
    // COPY_FILE_FAIL_IF_EXISTS: the temporary name is new; never replace anything here.
    const BOOL ok = CopyFileExW(from.c_str(), to.c_str(), copyProgress, &progress, &cancelFlag,
                                COPY_FILE_FAIL_IF_EXISTS);
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    result.bytes = progress.reported;
    if (ok) {
        // A file whose size did not reach a progress call (an empty one) is complete too.
        if (result.bytes == 0)
            result.bytes = result.sourceBytes;
        return result;
    }
    if (progress.cancelled || error == ERROR_REQUEST_ABORTED) {
        result.status = CopyStatus::Cancelled;
        return result;
    }
    result.detail = qt_error_string(static_cast<int>(error));
    result.status = canOpenForReading(from) ? CopyStatus::WriteFailed : CopyStatus::ReadFailed;
    return result;
}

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

bool renameNoReplace(const QString &from, const QString &to, QString *detail)
{
    // No MOVEFILE_COPY_ALLOWED: never a copy; no MOVEFILE_REPLACE_EXISTING: never a replace.
    if (MoveFileExW(native(from).c_str(), native(to).c_str(), 0))
        return true;
    setDetail(detail);
    return false;
}

bool replaceFile(const QString &from, const QString &to, QString *detail)
{
    // The user chose Replace, so a read-only target is replaced too: MoveFileEx refuses one,
    // so its read-only attribute goes first and comes back if the replace still fails (a
    // file open in another program, for example). The new file keeps its own attributes.
    const std::wstring target = native(to);
    const DWORD attributes = GetFileAttributesW(target.c_str());
    const bool readOnly = attributes != INVALID_FILE_ATTRIBUTES
                          && (attributes & FILE_ATTRIBUTE_READONLY)
                          && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    if (readOnly)
        SetFileAttributesW(target.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    if (MoveFileExW(native(from).c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
        return true;
    setDetail(detail);
    if (readOnly)
        SetFileAttributesW(target.c_str(), attributes);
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

bool removeFolder(const QString &path, QString *detail)
{
    // Explorer marks folders with a custom view or icon read-only, and RemoveDirectory refuses
    // such a folder ("Access is denied"). The user moved it, so the original goes (020-fix-7).
    const std::wstring name = native(path);
    const DWORD attributes = GetFileAttributesW(name.c_str());
    const bool readOnly = attributes != INVALID_FILE_ATTRIBUTES
                          && (attributes & FILE_ATTRIBUTE_READONLY);
    if (readOnly)
        SetFileAttributesW(name.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    if (RemoveDirectoryW(name.c_str()))
        return true;
    setDetail(detail);
    if (readOnly)
        SetFileAttributesW(name.c_str(), attributes);
    return false;
}

} // namespace duo::core::platform::transfer_os

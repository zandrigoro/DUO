#include "../transfer_os.h"

#include <QDir>
#include <QFileInfo>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>

#include <cstring>
#include <vector>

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

bool createJunction(const QString &linkTarget, const QString &link, QString *detail)
{
    // A junction is an empty folder with a mount-point reparse point: the target as an NT
    // path ("\\??\\C:\\x") and as it is shown ("C:\\x"). No special rights needed.
    const std::wstring shown = native(QDir::cleanPath(QFileInfo(linkTarget).absoluteFilePath()));
    const std::wstring substitute = L"\\??\\" + shown;
    const std::wstring name = native(link);
    if (!CreateDirectoryW(name.c_str(), nullptr)) {
        setDetail(detail);
        return false;
    }
    HANDLE handle = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        setDetail(detail);
        RemoveDirectoryW(name.c_str());
        return false;
    }
    // REPARSE_DATA_BUFFER (MountPointReparseBuffer), which only the driver kit declares.
    const auto substituteBytes = static_cast<WORD>(substitute.size() * sizeof(wchar_t));
    const auto shownBytes = static_cast<WORD>(shown.size() * sizeof(wchar_t));
    const WORD pathBytes = static_cast<WORD>(substituteBytes + sizeof(wchar_t) + shownBytes + sizeof(wchar_t));
    const WORD dataBytes = static_cast<WORD>(4 * sizeof(WORD) + pathBytes);
    std::vector<BYTE> buffer(8 + dataBytes, 0);
    auto put = [&buffer](std::size_t at, auto value) { std::memcpy(buffer.data() + at, &value, sizeof(value)); };
    put(0, DWORD{IO_REPARSE_TAG_MOUNT_POINT});
    put(4, dataBytes);
    put(8, WORD{0});                                                // substitute name offset
    put(10, substituteBytes);                                       // substitute name length
    put(12, static_cast<WORD>(substituteBytes + sizeof(wchar_t))); // print name offset
    put(14, shownBytes);                                            // print name length
    std::memcpy(buffer.data() + 16, substitute.data(), substituteBytes);
    std::memcpy(buffer.data() + 16 + substituteBytes + sizeof(wchar_t), shown.data(), shownBytes);
    DWORD returned = 0;
    const bool ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
                                    static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr);
    if (!ok)
        setDetail(detail);
    CloseHandle(handle);
    if (!ok)
        RemoveDirectoryW(name.c_str());
    return ok;
}

namespace {

// Opens `path` for reading its attributes only, links followed; folders too.
HANDLE openFollowed(const QString &path)
{
    return CreateFileW(native(path).c_str(), FILE_READ_ATTRIBUTES,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}

} // namespace

std::optional<FileIdentity> fileIdentity(const QString &path)
{
    HANDLE handle = openFollowed(path);
    if (handle == INVALID_HANDLE_VALUE)
        return std::nullopt;
    std::optional<FileIdentity> identity;
    FILE_ID_INFO id{};
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id))) {
        FileIdentity result;
        result.volume = id.VolumeSerialNumber;
        std::memcpy(&result.high, id.FileId.Identifier, 8);
        std::memcpy(&result.low, id.FileId.Identifier + 8, 8);
        identity = result;
    } else if (GetFileInformationByHandle(handle, &info)) { // older file systems
        FileIdentity result;
        result.volume = info.dwVolumeSerialNumber;
        result.low = (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
        identity = result;
    }
    CloseHandle(handle);
    return identity;
}

QString realPath(const QString &path)
{
    HANDLE handle = openFollowed(path);
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    std::vector<wchar_t> buffer(512);
    DWORD length = GetFinalPathNameByHandleW(handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                                             FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (length >= buffer.size()) {
        buffer.resize(length + 1);
        length = GetFinalPathNameByHandleW(handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                                           FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    CloseHandle(handle);
    if (length == 0 || length >= buffer.size())
        return {};
    QString result = QString::fromWCharArray(buffer.data(), static_cast<qsizetype>(length));
    if (result.startsWith(QLatin1String("\\\\?\\UNC\\")))
        result = QLatin1String("\\\\") + result.mid(8);
    else if (result.startsWith(QLatin1String("\\\\?\\")))
        result = result.mid(4);
    return QDir::cleanPath(QDir::fromNativeSeparators(result));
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

bool canRemove(const QString &path, QString *detail)
{
    // Asks for the right to delete and shares everything: refused when the rights are missing
    // or a program has it open without sharing. The link itself, never its target.
    const HANDLE handle = CreateFileW(native(path).c_str(), DELETE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        setDetail(detail);
        return false;
    }
    CloseHandle(handle);
    return true;
}

bool hasTrash(const QString &folder)
{
    // The Recycle Bin is on fixed disks; removable disks and network shares have none, and the
    // shell would delete the file for good there.
    wchar_t root[MAX_PATH + 1] = {};
    if (!GetVolumePathNameW(native(folder).c_str(), root, MAX_PATH))
        return false;
    return GetDriveTypeW(root) == DRIVE_FIXED;
}

QString trashNoteOf(const QString &where)
{
    const QFileInfo info(where);
    if (!info.fileName().startsWith(QLatin1String("$R")))
        return {};
    const QString note = info.absolutePath() + QLatin1String("/$I") + info.fileName().mid(2);
    return QFileInfo::exists(note) ? note : QString();
}

bool isRemovable(const QString &folder)
{
    wchar_t root[MAX_PATH + 1] = {};
    return GetVolumePathNameW(native(folder).c_str(), root, MAX_PATH)
           && GetDriveTypeW(root) == DRIVE_REMOVABLE;
}

QList<int> errorCodes(SystemErrorCause cause)
{
    switch (cause) {
    case SystemErrorCause::NoAccess:
        return {ERROR_ACCESS_DENIED};
    case SystemErrorCause::InUse:
        return {ERROR_SHARING_VIOLATION, ERROR_LOCK_VIOLATION};
    case SystemErrorCause::DiskFull:
        return {ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL};
    case SystemErrorCause::Other:
        break;
    }
    return {};
}

bool isSpecialFile(const QString &)
{
    return false; // no pipes, sockets or devices among files on Windows
}

} // namespace duo::core::platform::transfer_os

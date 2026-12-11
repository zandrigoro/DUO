#include "../transfer_os.h"

#include "windows_path.h"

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

#include <winternl.h> // NTSTATUS, for cfapi.h

#include <cfapi.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace duo::core::platform::transfer_os {

namespace {

// `path` as the user sees it: what a link holds.
std::wstring shownPath(const QString &path)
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
    bool downloaded = false; // its bytes were reported as they came: here only pause and cancel
    qint64 reported = 0;
    bool created = false;
    bool cancelled = false;
};

// Only the data stream counts: CopyFileEx also copies the streams beside it (the "Zone.Identifier" of every download,
// what editors add) and counts them in its totals, which then exceed the file's size and look like a change.
DWORD CALLBACK copyProgress(LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER streamTransferred,
                            DWORD stream, DWORD, HANDLE, HANDLE, LPVOID data)
{
    auto *progress = static_cast<CopyProgress *>(data);
    progress->created = true; // the first call comes when the target is there
    if (stream != 1)
        return PROGRESS_CONTINUE;
    const qint64 now = streamTransferred.QuadPart;
    const qint64 delta = now - progress->reported;
    if (delta <= 0)
        return PROGRESS_CONTINUE;
    progress->reported = now;
    if (*progress->onBlock && !(*progress->onBlock)(progress->downloaded ? 0 : delta)) {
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

// The Cloud Files API, loaded when it is needed: DUO starts without it.
template<typename Function>
Function cloudFunction(const char *name)
{
    static const HMODULE library = LoadLibraryExW(L"cldapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return library ? reinterpret_cast<Function>(reinterpret_cast<void *>(GetProcAddress(library, name))) : nullptr;
}

// Gets the data of the cloud-only file `path` and calls `onBlock` with the bytes as they come, with
// 0 while none do. ERROR_REQUEST_ABORTED: `onBlock` stopped it. ERROR_NOT_A_CLOUD_FILE: the data is
// somewhere else (an archive on tape); reading gets it.
// Not by reading: with the settings of OneDrive already opening the file for that waits for the
// whole of it, and nothing cancels such a wait before Windows gives up after a minute.
DWORD download(const std::wstring &path, qint64 size, const CopyBlockCallback &onBlock)
{
    static const auto hydrate = cloudFunction<decltype(&CfHydratePlaceholder)>("CfHydratePlaceholder");
    if (!hydrate)
        return ERROR_NOT_A_CLOUD_FILE;
    const HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return GetLastError();
    OVERLAPPED waiting{};
    waiting.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    LARGE_INTEGER wholeFile{};
    wholeFile.QuadPart = -1;
    const HRESULT started = hydrate(file, LARGE_INTEGER{}, wholeFile, CF_HYDRATE_FLAG_NONE, &waiting);
    DWORD error = FAILED(started) ? static_cast<DWORD>(HRESULT_CODE(started)) : ERROR_SUCCESS;
    qint64 reported = 0;
    if (error == ERROR_IO_PENDING) {
        bool goOn = true;
        while (goOn && WaitForSingleObject(waiting.hEvent, 100) == WAIT_TIMEOUT) {
            FILE_STANDARD_INFO now{};
            GetFileInformationByHandleEx(file, FileStandardInfo, &now, sizeof(now));
            const qint64 here = std::clamp<qint64>(now.AllocationSize.QuadPart, reported, size);
            goOn = !onBlock || onBlock(here - reported);
            reported = here;
        }
        if (!goOn)
            CancelIoEx(file, &waiting);
        DWORD bytes = 0;
        error = GetOverlappedResult(file, &waiting, &bytes, TRUE) ? ERROR_SUCCESS : GetLastError();
        if (!goOn)
            error = ERROR_REQUEST_ABORTED;
    }
    CloseHandle(waiting.hEvent);
    CloseHandle(file);
    if (error == ERROR_SUCCESS && onBlock && !onBlock(size - reported))
        error = ERROR_REQUEST_ABORTED;
    return error;
}

bool isCloudOnlyWith(DWORD attributes)
{
    constexpr DWORD kElsewhere =
        FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_OFFLINE;
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)
           && (attributes & kElsewhere);
}

} // namespace

bool isCloudOnly(const QString &path)
{
    return isCloudOnlyWith(GetFileAttributesW(windowsPath(path).c_str()));
}

QString cloudName(const QString &path)
{
    static const auto ask = cloudFunction<decltype(&CfGetSyncRootInfoByPath)>("CfGetSyncRootInfoByPath");
    CF_SYNC_ROOT_PROVIDER_INFO info{};
    DWORD bytes = 0;
    if (!ask || FAILED(ask(windowsPath(path).c_str(), CF_SYNC_ROOT_INFO_PROVIDER, &info, sizeof(info), &bytes)))
        return {};
    info.ProviderName[std::size(info.ProviderName) - 1] = L'\0';
    // "OneDrive - Personal", "OneDrive - <company>"
    return QString::fromWCharArray(info.ProviderName).section(QLatin1String(" - "), 0, 0).trimmed();
}

CopyResult copyFile(const QString &source, const QString &target, const CopyBlockCallback &onBlock,
                    const CopyOptions &)
{
    const std::wstring from = windowsPath(source);
    const std::wstring to = windowsPath(target);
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
    if (isCloudOnlyWith(data.dwFileAttributes)) {
        const DWORD error = download(from, result.sourceBytes, onBlock);
        if (error == ERROR_REQUEST_ABORTED) {
            result.status = CopyStatus::Cancelled;
            return result;
        }
        if (error != ERROR_SUCCESS && error != ERROR_NOT_A_CLOUD_FILE) {
            result.status = CopyStatus::ReadFailed;
            result.detail = qt_error_string(static_cast<int>(error));
            return result;
        }
        progress.downloaded = error == ERROR_SUCCESS;
    }
    BOOL cancelFlag = FALSE;
    // COPY_FILE_FAIL_IF_EXISTS: the temporary name is new; never replace anything here.
    const BOOL ok = CopyFileExW(from.c_str(), to.c_str(), copyProgress, &progress, &cancelFlag,
                                COPY_FILE_FAIL_IF_EXISTS);
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    result.bytes = progress.reported;
    result.created = ok || progress.created;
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
    const DWORD from = GetFileAttributesW(windowsPath(source).c_str());
    if (from == INVALID_FILE_ATTRIBUTES)
        return;
    const std::wstring to = windowsPath(target);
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
    const HANDLE handle = CreateFileW(windowsPath(path).c_str(), FILE_WRITE_ATTRIBUTES,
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
    if (CreateSymbolicLinkW(windowsPath(link).c_str(), shownPath(linkTarget).c_str(), flags))
        return true;
    setDetail(detail);
    return false;
}

bool createJunction(const QString &linkTarget, const QString &link, QString *detail)
{
    // A junction is an empty folder with a mount-point reparse point: the target as an NT
    // path ("\\??\\C:\\x") and as it is shown ("C:\\x"). No special rights needed.
    const std::wstring shown = shownPath(QDir::cleanPath(QFileInfo(linkTarget).absoluteFilePath()));
    const std::wstring substitute = L"\\??\\" + shown;
    const std::wstring name = windowsPath(link);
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
    return CreateFileW(windowsPath(path).c_str(), FILE_READ_ATTRIBUTES,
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
    if (MoveFileExW(windowsPath(from).c_str(), windowsPath(to).c_str(), 0))
        return true;
    setDetail(detail);
    return false;
}

bool replaceFile(const QString &from, const QString &to, QString *detail)
{
    // The user chose Replace, so a read-only target is replaced too: MoveFileEx refuses one,
    // so its read-only attribute goes first and comes back if the replace still fails (a
    // file open in another program, for example). The new file keeps its own attributes.
    const std::wstring target = windowsPath(to);
    const DWORD attributes = GetFileAttributesW(target.c_str());
    const bool readOnly = attributes != INVALID_FILE_ATTRIBUTES
                          && (attributes & FILE_ATTRIBUTE_READONLY)
                          && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    if (readOnly)
        SetFileAttributesW(target.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    if (MoveFileExW(windowsPath(from).c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
        return true;
    setDetail(detail);
    if (readOnly)
        SetFileAttributesW(target.c_str(), attributes);
    return false;
}

bool removeFile(const QString &path, QString *detail)
{
    const std::wstring name = windowsPath(path);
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
    const std::wstring name = windowsPath(path);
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
    const HANDLE handle = CreateFileW(windowsPath(path).c_str(), DELETE,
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

namespace {

constexpr wchar_t kPolicies[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";

std::optional<DWORD> registryNumber(HKEY root, const std::wstring &key, const wchar_t *name)
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return std::nullopt;
    return value;
}

// A policy of the computer or of the user.
std::optional<DWORD> policy(const wchar_t *name)
{
    const std::optional<DWORD> computer = registryNumber(HKEY_LOCAL_MACHINE, kPolicies, name);
    return computer ? computer : registryNumber(HKEY_CURRENT_USER, kPolicies, name);
}

// "\\?\C:\" for anything on C:, the mount point for a disk in a folder; empty when unknown.
std::wstring volumeRoot(const QString &path)
{
    wchar_t root[MAX_PATH + 1] = {};
    return GetVolumePathNameW(windowsPath(path).c_str(), root, MAX_PATH) ? std::wstring(root) : std::wstring();
}

// Where the shell keeps what the user set for the Recycle Bin of the disk with this root.
std::wstring recycleBinKey(const std::wstring &root)
{
    wchar_t volume[MAX_PATH + 1] = {}; // "\\?\Volume{guid}\"
    if (!GetVolumeNameForVolumeMountPointW(root.c_str(), volume, MAX_PATH))
        return {};
    const std::wstring name(volume);
    const std::size_t from = name.find(L'{');
    const std::size_t to = name.find(L'}');
    if (from == std::wstring::npos || to == std::wstring::npos)
        return {};
    return L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\"
           + name.substr(from, to - from + 1);
}

} // namespace

bool hasTrash(const QString &folder)
{
    // The Recycle Bin is on fixed disks; removable disks and network shares have none, and the
    // shell would delete the file for good there. The same where the user or a policy turned it off.
    const std::wstring root = volumeRoot(folder);
    if (root.empty() || GetDriveTypeW(root.c_str()) != DRIVE_FIXED)
        return false;
    if (policy(L"NoRecycleFiles").value_or(0) != 0)
        return false;
    const std::wstring key = recycleBinKey(root);
    return key.empty() || registryNumber(HKEY_CURRENT_USER, key, L"NukeOnDelete").value_or(0) == 0;
}

std::optional<qint64> trashLimit(const QString &folder)
{
    constexpr qint64 kMiB = 1024 * 1024;
    const std::wstring root = volumeRoot(folder);
    ULARGE_INTEGER total{};
    const bool known = !root.empty() && GetDiskFreeSpaceExW(root.c_str(), nullptr, &total, nullptr);
    const qint64 disk = known ? static_cast<qint64>(total.QuadPart) : 0;
    if (const std::optional<DWORD> percent = policy(L"RecycleBinSize"); percent && known)
        return disk / 100 * static_cast<qint64>(*percent);
    const std::wstring key = root.empty() ? std::wstring() : recycleBinKey(root);
    if (!key.empty()) {
        if (const std::optional<DWORD> megabytes = registryNumber(HKEY_CURRENT_USER, key, L"MaxCapacity"))
            return static_cast<qint64>(*megabytes) * kMiB;
    }
    if (!known)
        return std::nullopt;
    // Never set: what Windows gives a new disk, 10 % of its first 40 GB and 5 % of the rest.
    constexpr qint64 kFirst = 40LL * 1024 * kMiB;
    return std::min(disk, kFirst) / 10 + std::max<qint64>(0, disk - kFirst) / 20;
}

bool trashTakesPath(const QString &path)
{
    if (path.size() < MAX_PATH)
        return true;
    const std::wstring name = windowsPath(path);
    const DWORD needed = GetShortPathNameW(name.c_str(), nullptr, 0); // with the null at the end
    if (needed == 0)
        return false;
    constexpr DWORD kPrefix = 4; // "\\?\", which the short form keeps
    return needed - kPrefix <= MAX_PATH;
}

qint64 clusterBytes(const QString &folder)
{
    const std::wstring root = volumeRoot(folder);
    DWORD sectors = 0;
    DWORD bytes = 0;
    DWORD freeClusters = 0;
    DWORD clusters = 0;
    if (root.empty() || !GetDiskFreeSpaceW(root.c_str(), &sectors, &bytes, &freeClusters, &clusters))
        return 0;
    return static_cast<qint64>(sectors) * bytes;
}

bool isTakenAsWritten(const QString &path)
{
    // Not "." and "..": a clean path has none.
    const QStringList names = QDir::cleanPath(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return std::none_of(names.begin(), names.end(), [](const QString &name) {
        return name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '));
    });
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
    const std::wstring root = volumeRoot(folder);
    return !root.empty() && GetDriveTypeW(root.c_str()) == DRIVE_REMOVABLE;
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
    case SystemErrorCause::BadName:
        return {ERROR_INVALID_NAME, ERROR_FILENAME_EXCED_RANGE};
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

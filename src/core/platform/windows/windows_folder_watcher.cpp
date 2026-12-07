#include "duo/core/platform/folder_watcher.h"

#include <QDir>
#include <QFileInfo>
#include <QWinEventNotifier>

#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace duo::core::platform {

namespace {

// 64 KB: the largest buffer ReadDirectoryChangesW accepts for a folder on a network share,
// and room for about 1,500 changes between two reads of the buffer. When more come at once
// the OS reports an overflow (failed(): a full re-read, which is what a pane does anyway).
constexpr DWORD kBufferBytes = 64 * 1024;

constexpr DWORD kFolderFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME
                                | FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SIZE
                                | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION;
constexpr DWORD kParentFilter = FILE_NOTIFY_CHANGE_DIR_NAME;

std::wstring nativePath(const QString &path)
{
    QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (native.size() >= MAX_PATH && !native.startsWith(QLatin1String("\\\\?\\"))) {
        if (native.startsWith(QLatin1String("\\\\")))
            native = QLatin1String("\\\\?\\UNC\\") + native.mid(2);
        else
            native = QLatin1String("\\\\?\\") + native;
    }
    return native.toStdWString();
}

// One ReadDirectoryChangesW on one folder, waited for in the Qt event loop.
class DirectoryWatch
{
public:
    DirectoryWatch() = default;
    DirectoryWatch(const DirectoryWatch &) = delete;
    DirectoryWatch &operator=(const DirectoryWatch &) = delete;
    ~DirectoryWatch() { close(); }

    bool isOpen() const { return m_handle != INVALID_HANDLE_VALUE; }

    // Opens the folder and starts the first wait; `onReady` runs when changes have come.
    template<typename Callback>
    bool open(const QString &path, DWORD filter, QObject *context, Callback onReady)
    {
        m_filter = filter;
        // Shared for reading, writing and deleting: the folder can still be renamed, moved
        // and deleted by others while it is watched.
        m_handle = CreateFileW(nativePath(path).c_str(), FILE_LIST_DIRECTORY,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                               nullptr);
        if (m_handle == INVALID_HANDLE_VALUE)
            return false;
        m_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_buffer.assign(kBufferBytes / sizeof(DWORD), 0);
        m_notifier = new QWinEventNotifier(m_event, context);
        QObject::connect(m_notifier, &QWinEventNotifier::activated, context, onReady);
        if (!m_event || !issue()) {
            close();
            return false;
        }
        return true;
    }

    // Result of a finished wait.
    enum class Outcome { Changes, Overflow, Error };

    // Takes the result of the finished wait and starts the next one (unless it failed).
    // `visit(action, name)` gets each reported change.
    template<typename Visitor>
    Outcome take(Visitor visit)
    {
        if (!isOpen())
            return Outcome::Error;
        DWORD bytes = 0;
        if (!GetOverlappedResult(m_handle, &m_overlapped, &bytes, FALSE)) {
            if (GetLastError() == ERROR_IO_INCOMPLETE)
                return Outcome::Changes; // not finished: a late activation, nothing to read
            close();
            return Outcome::Error;
        }
        // Copied out before the next wait starts writing into the buffer.
        std::vector<DWORD> data;
        if (bytes > 0)
            data.assign(m_buffer.begin(), m_buffer.begin() + (bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
        if (!issue()) {
            close();
            return Outcome::Error;
        }
        if (bytes == 0)
            return Outcome::Overflow; // the OS buffer overflowed: changes were lost
        const auto *bytesBegin = reinterpret_cast<const char *>(data.data());
        DWORD offset = 0;
        for (;;) {
            const auto *info = reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(bytesBegin + offset);
            visit(info->Action, QString::fromWCharArray(info->FileName,
                                                        info->FileNameLength / sizeof(WCHAR)));
            if (info->NextEntryOffset == 0 || offset + info->NextEntryOffset >= bytes)
                break;
            offset += info->NextEntryOffset;
        }
        return Outcome::Changes;
    }

    void close()
    {
        if (m_notifier) {
            // Later: close() may run inside the notifier's own signal.
            m_notifier->setEnabled(false);
            m_notifier->deleteLater();
            m_notifier = nullptr;
        }
        if (m_handle != INVALID_HANDLE_VALUE) {
            // The OS must be done with the buffer before it is freed.
            if (CancelIoEx(m_handle, &m_overlapped) || GetLastError() != ERROR_NOT_FOUND) {
                DWORD bytes = 0;
                GetOverlappedResult(m_handle, &m_overlapped, &bytes, TRUE);
            }
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
        }
        if (m_event) {
            CloseHandle(m_event);
            m_event = nullptr;
        }
    }

private:
    bool issue()
    {
        m_overlapped = OVERLAPPED{};
        m_overlapped.hEvent = m_event;
        return ReadDirectoryChangesW(m_handle, m_buffer.data(), kBufferBytes, FALSE, m_filter,
                                     nullptr, &m_overlapped, nullptr)
               != 0;
    }

    HANDLE m_handle = INVALID_HANDLE_VALUE;
    HANDLE m_event = nullptr;
    OVERLAPPED m_overlapped{};
    DWORD m_filter = 0;
    std::vector<DWORD> m_buffer; // DWORD-aligned, as ReadDirectoryChangesW needs
    QWinEventNotifier *m_notifier = nullptr;
};

class WindowsFolderWatcher final : public FolderWatcher
{
public:
    explicit WindowsFolderWatcher(const QString &path)
    {
        const QString clean = QDir::cleanPath(path);
        if (!m_folder.open(clean, kFolderFilter, this, [this] { onFolder(); }))
            return;
        // The parent: only to notice the folder itself being renamed, moved or deleted.
        const QFileInfo info(clean);
        m_name = info.fileName();
        if (!m_name.isEmpty() && !info.isRoot())
            m_parent.open(info.path(), kParentFilter, this, [this] { onParent(); });
    }

    bool isWatching() const override { return m_folder.isOpen(); }

private:
    void onFolder()
    {
        bool any = false;
        QString oldName;
        QList<std::pair<QString, QString>> renames;
        const auto outcome = m_folder.take([&](DWORD action, const QString &name) {
            any = true;
            if (action == FILE_ACTION_RENAMED_OLD_NAME) {
                oldName = name;
            } else if (action == FILE_ACTION_RENAMED_NEW_NAME) {
                if (!oldName.isEmpty())
                    renames.append({oldName, name});
                oldName.clear();
            }
        });
        if (outcome == DirectoryWatch::Outcome::Error) {
            // The folder was deleted, or its drive is gone: the handle is closed already, so
            // a pending delete can finish before the pane reads again.
            m_parent.close();
            emit failed();
            return;
        }
        if (outcome == DirectoryWatch::Outcome::Overflow) {
            emit failed();
            return;
        }
        if (!any)
            return;
        // The signals last: a receiver may delete this watcher.
        for (const auto &[from, to] : std::as_const(renames))
            emit renamed(from, to);
        emit changed();
    }

    void onParent()
    {
        bool mine = false;
        const auto outcome = m_parent.take([&](DWORD, const QString &name) {
            if (QString::compare(name, m_name, Qt::CaseInsensitive) == 0)
                mine = true;
        });
        if (outcome == DirectoryWatch::Outcome::Overflow)
            mine = true; // it may have been among the lost ones
        if (mine)
            emit changed();
    }

    DirectoryWatch m_folder;
    DirectoryWatch m_parent;
    QString m_name;
};

} // namespace

std::unique_ptr<FolderWatcher> createFolderWatcher(const QString &path)
{
    return std::make_unique<WindowsFolderWatcher>(path);
}

} // namespace duo::core::platform

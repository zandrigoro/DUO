#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace duo::core::platform {

// Watches one local folder (its own entries, not its subfolders) for changes.
//
// A watcher only gives hints: "something changed here". It never says what the folder holds
// now; the truth is always a new read of the folder. The signals come on the thread that
// created the watcher, from its event loop. Deleting the watcher stops the watching.
//
// One implementation per OS (createFolderWatcher):
// - Windows: ReadDirectoryChangesW with a 64 KB buffer on the folder (names, sizes, dates,
//   attributes), plus one on its parent for folder names only, so that renaming, moving or
//   deleting the folder itself is noticed. The OS names renames (renamed()).
// - Linux and macOS: QFileSystemWatcher (inotify, kqueue), on the folder and its parent.
//   It reports added, removed and renamed entries and attribute changes, but not new
//   contents written into a file that stays (size and time of such a file show after the
//   next re-read) and it never names renames.
class FolderWatcher : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // False when the OS refused to watch the folder (it does not exist, no access, no more
    // watches) or the watching stopped with an error (failed() was emitted).
    virtual bool isWatching() const = 0;

signals:
    // Something in the folder (or the folder itself) changed: read it again.
    void changed();
    // The OS reported that the entry `oldName` was renamed to `newName` in the folder. Comes
    // with (or before) changed(); lets a re-read keep the renamed item's selection.
    void renamed(const QString &oldName, const QString &newName);
    // Changes were lost (the OS buffer overflowed) or the watching stopped with an error
    // (then isWatching() is false): read the whole folder again.
    void failed();
};

// Makes the watcher of this OS for `path` (see FolderWatcher). Never nullptr; check
// isWatching(). Call it on a thread with an event loop.
std::unique_ptr<FolderWatcher> createFolderWatcher(const QString &path);

// How Core makes watchers: the OS one by default, a fake one in tests.
using FolderWatcherFactory = std::function<std::unique_ptr<FolderWatcher>(const QString &path)>;

} // namespace duo::core::platform

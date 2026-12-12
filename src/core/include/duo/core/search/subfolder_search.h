#pragma once

#include "duo/core/folders/folder_item.h"
#include "duo/core/search/name_matcher.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

namespace duo::core {

// Search in subfolders (task 035): walks a folder and all its subfolders on a worker thread
// and collects every item (file or folder) whose name matches. Each folder is read through the
// Platform layer (platform::listDirectory), as the file list reads one.
//
// - Folder links (symbolic links, Windows junctions and mount points) are listed when their
//   name matches but never walked into: no loops, no files walked twice.
// - A folder on another device than the root (macOS and Linux: another st_dev, such as a mount
//   point, /proc or a network share; task 036) is listed but not walked into, as Windows does
//   with mount points.
// - Hidden items are left out unless `showHidden`; a hidden folder is then not walked either.
// - A folder that cannot be read is skipped and counted (unreadable()).
// - Folders are walked nearest first (breadth first), so the nearest results come first.
//
// The window thread takes the results in batches: found() comes at most once per kBatchMs
// while new items wait (takeFound()), finished() once when the walk ends by itself. stop() and
// a new start() end the old walk at once: nothing of it is reported any more, and its worker
// stops within a few milliseconds (it checks after every few entries).
class SubfolderSearch : public QObject
{
    Q_OBJECT

public:
    static constexpr int kBatchMs = 100;

    // The device (file system) a folder is on; empty when it cannot be told.
    using DeviceId = std::function<std::optional<quint64>(const QString &path)>;

    explicit SubfolderSearch(QObject *parent = nullptr);
    // Stops the walk; does not wait for its worker.
    ~SubfolderSearch() override;

    // Starts a walk of `root` (an absolute path). A running walk is stopped first.
    void start(const QString &root, const NameMatcher &matcher, bool showHidden);
    // Stops the running walk; what was taken stays taken. Nothing when none runs.
    void stop();
    // How the next walks tell the device of a folder (default: platform::folderDeviceId). For
    // tests, to fake a second device.
    void setDeviceId(DeviceId deviceId) { m_deviceId = std::move(deviceId); }

    // A walk runs (started, not stopped, not finished).
    bool isRunning() const { return m_running; }
    // Of the last walk: folders read so far, items found so far (also those not taken yet),
    // folders that could not be read.
    qint64 foldersRead() const;
    qint64 foundCount() const;
    qint64 unreadable() const;

    // The items found since the last call, in the order they were found. FolderItem::folder is
    // the item's folder relative to the root, "/" between the parts.
    QList<FolderItem> takeFound();

    // Waits until the worker of the last walk has ended (after stop() or the end); false on
    // timeout. For tests.
    bool waitForWorker(int ms) const;

signals:
    // New items wait in takeFound().
    void found();
    // The walk has ended by itself; the last items wait in takeFound().
    void finished();

private:
    struct Run;
    void poll();

    std::shared_ptr<Run> m_run;
    DeviceId m_deviceId;
    bool m_running = false;
    QTimer m_timer;
};

} // namespace duo::core

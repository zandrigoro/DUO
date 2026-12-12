#pragma once

#include "duo/core/folders/folder_item.h"

#include <QList>
#include <QString>

#include <functional>
#include <optional>

namespace duo::core::platform {

enum class ListOutcome {
    Done,
    Stopped, // onBatch asked to stop
    NotFound,
    AccessDenied,
    DeviceNotReady,
    IoError,
};

// Lists one directory level (no "." and ".."), hidden and system entries included, on the
// caller's thread, appending to `items`. Calls onBatch(entriesSoFar) after every `batchSize`
// entries; it returns true to stop. Sizes are set for files only; times are in UTC.
// One implementation per OS: Windows reads the directory with FindFirstFileEx (about twice
// as fast as QDirIterator for 100,000 entries), the others with Qt.
ListOutcome listDirectory(const QString &path, QList<FolderItem> &items, int batchSize,
                          const std::function<bool(qsizetype entriesSoFar)> &onBatch);

// The device (file system) a folder is on, to tell a mount point inside a tree (task 036).
// macOS and Linux: st_dev of the folder itself (a link is not followed). Windows: empty, as
// the lister already marks mount points and junctions as links. Empty when the folder cannot
// be looked at.
std::optional<quint64> folderDeviceId(const QString &path);

} // namespace duo::core::platform

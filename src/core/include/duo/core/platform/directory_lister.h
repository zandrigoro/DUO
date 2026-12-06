#pragma once

#include "duo/core/folders/folder_item.h"

#include <QList>
#include <QString>

#include <functional>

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

} // namespace duo::core::platform

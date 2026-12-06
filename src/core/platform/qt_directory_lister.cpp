#include "duo/core/platform/directory_lister.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QTimeZone>

namespace duo::core::platform {

ListOutcome listDirectory(const QString &path, QList<FolderItem> &items, int batchSize,
                          const std::function<bool(qsizetype)> &onBatch)
{
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();

        FolderItem item;
        item.name = info.fileName();
        item.isFolder = info.isDir();
        item.isHidden = info.isHidden();
        item.isSymbolicLink = info.isSymLink();
        if (!item.isFolder)
            item.size = info.size();
        // Asked in UTC directly: lastModified().toUTC() goes through the local time zone and
        // made reading 100,000 entries about 5 times slower.
        item.lastModifiedUtc = info.lastModified(QTimeZone::UTC);
        items.append(std::move(item));

        if (items.size() % batchSize == 0 && onBatch && onBatch(items.size()))
            return ListOutcome::Stopped;
    }
    return ListOutcome::Done;
}

} // namespace duo::core::platform

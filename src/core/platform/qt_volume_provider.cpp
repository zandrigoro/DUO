#include "qt_volume_provider.h"

#include <QStorageInfo>

namespace duo::core::platform {

QList<VolumeInfo> QtVolumeProvider::volumes()
{
    QList<VolumeInfo> result;
    const QList<QStorageInfo> mounted = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &storage : mounted) {
        if (!storage.isValid())
            continue;
        VolumeInfo info;
        info.rootPath = storage.rootPath();
        info.label = storage.name();
        info.fileSystem = QString::fromUtf8(storage.fileSystemType());
        info.device = QString::fromUtf8(storage.device());
        info.isReady = storage.isReady();
        info.isReadOnly = storage.isReadOnly();
        if (info.isReady) {
            info.totalBytes = storage.bytesTotal();
            info.freeBytes = storage.bytesAvailable();
        }
        result.append(info);
    }
    return result;
}

} // namespace duo::core::platform

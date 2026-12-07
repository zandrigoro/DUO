#include "duo/core/platform/volume_root.h"

#include "duo/core/platform/path_case.h"

#include <QDir>
#include <QStorageInfo>

namespace duo::core::platform {

namespace {

QString withSlash(QString path)
{
    path = QDir::fromNativeSeparators(path);
    if (!path.endsWith(QLatin1Char('/')))
        path += QLatin1Char('/');
    return path;
}

} // namespace

QString volumeRootOf(const QString &path)
{
    const QStorageInfo storage(path);
    if (!storage.isValid())
        return {};
    return withSlash(storage.rootPath());
}

bool isVolumeReady(const QString &rootPath)
{
    if (rootPath.isEmpty())
        return false;
    // Qt finds the volume that holds the path: after an unmount on Linux or macOS the mount
    // point is an ordinary folder of the volume above it, so the root differs.
    const QStorageInfo storage(rootPath);
    return storage.isValid() && storage.isReady()
           && QString::compare(withSlash(storage.rootPath()), withSlash(rootPath),
                               defaultPathCaseSensitivity(rootPath))
                  == 0;
}

} // namespace duo::core::platform

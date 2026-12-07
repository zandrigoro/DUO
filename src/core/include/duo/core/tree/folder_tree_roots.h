#pragma once

#include "duo/core/platform/known_folders.h"
#include "duo/core/platform/platform_os.h"
#include "duo/core/platform/volume_provider.h"

#include <QList>
#include <QString>

#include <functional>

namespace duo::core {

enum class TreeRootKind {
    Home,
    Desktop,
    Documents,
    Downloads,
    Volume,
};

// One top-level node of the folder tree.
struct TreeRoot
{
    TreeRootKind kind = TreeRootKind::Volume;
    QString path;
    // Volumes only: the shown name ("System (C:)", "C:", "/", "USB"). The known folders get
    // their translated names from the app.
    QString label;

    bool operator==(const TreeRoot &) const = default;
};

// The roots of the folder tree, the same as "Places" (servers and clouds come later):
// 1. Home; on Windows then Desktop, Documents, Downloads (skipped when the OS gives no path
//    or folderExists says it is missing);
// 2. the volumes: on Windows the drive letters; on macOS and Linux "/" first, then the
//    mounted volumes the user works with (under /Volumes, /media, /mnt, /run/media); system
//    mounts (/boot, /proc, /run, snaps, ...) are not shown.
// Pure: the OS facts come in as arguments, so every OS family can be tested anywhere.
QList<TreeRoot> folderTreeRoots(platform::PlatformOs os, const platform::KnownFolders &known,
                                const QList<platform::VolumeInfo> &volumes,
                                const std::function<bool(const QString &path)> &folderExists);

// The roots of this computer (Platform layer services). Reads the disk: call it on a worker
// thread.
QList<TreeRoot> currentFolderTreeRoots();

} // namespace duo::core

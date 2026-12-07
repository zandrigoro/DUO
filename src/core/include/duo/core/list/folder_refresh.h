#pragma once

#include "duo/core/folders/folder_item.h"

#include <QList>
#include <QString>

#include <functional>
#include <utility>
#include <vector>

namespace duo::core {

// A rename the OS reported in a watched folder: old name, new name.
using ReportedRename = std::pair<QString, QString>;

// What changed between two reads of the same folder. Made on a worker thread.
struct ListingDiff
{
    // For each item of the new read: the index of the same item in the old read, or -1 when
    // it is new. The same item: the same name, or a rename the OS reported (old name gone,
    // new name new), so a renamed item keeps its selection.
    std::vector<int> previous;
    // For each item of the new read: it was there before and something about it changed
    // (name, size, dates, attributes, hidden, kind).
    std::vector<char> changed;
    // Something was added, removed or changed.
    bool anyChange = false;
};

// Compares two reads of one folder (`before` and `after` in any order). Thread-safe.
ListingDiff diffListings(const QList<FolderItem> &before, const QList<FolderItem> &after,
                         const QList<ReportedRename> &renames = {});

// How the existence of folders and volumes is checked when the shown folder is gone.
// Called on a worker thread.
struct VolumeChecks
{
    std::function<bool(const QString &rootPath)> isVolumeReady;
    std::function<bool(const QString &path)> isFolder;

    // The real ones (Platform layer, QFileInfo).
    static VolumeChecks system();
};

// What to do when a re-read finds that the shown folder no longer exists.
struct VanishedFolderPlan
{
    // The volume (drive, share, mounted disk) the folder was on is gone, not just the folder:
    // the pane stays and waits for it.
    bool volumeUnavailable = false;
    // Otherwise: the nearest parent folder that still exists, to show instead.
    QString openPath;
};

// `volumeRoot`: the root of the volume the folder was on when it was last read (empty when
// unknown). When no parent exists at all, the volume counts as unavailable. Thread-safe.
VanishedFolderPlan planForVanishedFolder(const QString &path, const QString &volumeRoot,
                                         const VolumeChecks &checks);

// The parent folder of `path`, or empty at a drive, share or file-system root.
QString parentFolderPath(const QString &path);

} // namespace duo::core

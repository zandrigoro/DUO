#include "duo/core/list/folder_refresh.h"

#include "duo/core/platform/volume_root.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>

namespace duo::core {

namespace {

bool sameShownItem(const FolderItem &a, const FolderItem &b)
{
    return a.name == b.name && a.folder == b.folder && a.isFolder == b.isFolder && a.isHidden == b.isHidden
           && a.isSymbolicLink == b.isSymbolicLink && a.size == b.size
           && a.lastModifiedUtc == b.lastModifiedUtc && a.createdUtc == b.createdUtc
           && a.lastAccessUtc == b.lastAccessUtc && a.attributes == b.attributes;
}

QHash<QString, int> indexByName(const QList<FolderItem> &items)
{
    QHash<QString, int> index;
    index.reserve(items.size());
    for (int i = 0; i < items.size(); ++i)
        index.insert(items[i].relativePath(), i);
    return index;
}

} // namespace

ListingDiff diffListings(const QList<FolderItem> &before, const QList<FolderItem> &after,
                         const QList<ReportedRename> &renames)
{
    ListingDiff diff;
    const auto count = static_cast<std::size_t>(after.size());
    diff.previous.assign(count, -1);
    diff.changed.assign(count, 0);

    // Names are unique in a folder listing, exactly as written on disk (relative paths among
    // search results).
    const QHash<QString, int> beforeByName = indexByName(before);
    std::vector<char> matched(static_cast<std::size_t>(before.size()), 0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto found = beforeByName.constFind(after[static_cast<qsizetype>(i)].relativePath());
        if (found == beforeByName.cend())
            continue;
        diff.previous[i] = *found;
        matched[static_cast<std::size_t>(*found)] = 1;
    }

    // A reported rename: the old name is gone and the new name is new.
    if (!renames.isEmpty()) {
        const QHash<QString, int> afterByName = indexByName(after);
        for (const auto &[oldName, newName] : renames) {
            const auto from = beforeByName.constFind(oldName);
            const auto to = afterByName.constFind(newName);
            if (from == beforeByName.cend() || to == afterByName.cend())
                continue;
            const auto oldIndex = static_cast<std::size_t>(*from);
            const auto newIndex = static_cast<std::size_t>(*to);
            if (matched[oldIndex] || diff.previous[newIndex] >= 0)
                continue;
            diff.previous[newIndex] = *from;
            matched[oldIndex] = 1;
        }
    }

    std::size_t kept = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const int old = diff.previous[i];
        if (old < 0) {
            diff.anyChange = true; // added
            continue;
        }
        ++kept;
        if (!sameShownItem(before[old], after[static_cast<qsizetype>(i)])) {
            diff.changed[i] = 1;
            diff.anyChange = true;
        }
    }
    if (kept != static_cast<std::size_t>(before.size()))
        diff.anyChange = true; // removed
    return diff;
}

VolumeChecks VolumeChecks::system()
{
    return {platform::isVolumeReady, [](const QString &path) { return QFileInfo(path).isDir(); }};
}

QString parentFolderPath(const QString &path)
{
    if (path.isEmpty())
        return {};
    const QString clean = QDir::cleanPath(path);
    const QString parent = QFileInfo(clean).path();
    if (parent.isEmpty() || parent == QLatin1String(".") || parent == clean)
        return {};
    // "//server/share" is the root of a network share: "//server" is not a folder.
    if (parent.startsWith(QLatin1String("//")) && parent.indexOf(QLatin1Char('/'), 2) < 0)
        return {};
    return parent;
}

VanishedFolderPlan planForVanishedFolder(const QString &path, const QString &volumeRoot,
                                         const VolumeChecks &checks)
{
    VanishedFolderPlan plan;
    if (!volumeRoot.isEmpty() && !checks.isVolumeReady(volumeRoot)) {
        plan.volumeUnavailable = true;
        return plan;
    }
    for (QString parent = parentFolderPath(path); !parent.isEmpty();
         parent = parentFolderPath(parent)) {
        if (checks.isFolder(parent)) {
            plan.openPath = parent;
            return plan;
        }
    }
    plan.volumeUnavailable = true; // not even the root is there
    return plan;
}

} // namespace duo::core

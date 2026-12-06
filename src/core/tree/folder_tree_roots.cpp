#include "duo/core/tree/folder_tree_roots.h"

#include "duo/core/platform/platform_services.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace duo::core {

namespace {

QString cleanRoot(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

// "C:" for "C:/".
QString driveName(const QString &rootPath)
{
    QString name = rootPath; // cleaned: '/' separators
    while (name.size() > 2 && name.endsWith(QLatin1Char('/')))
        name.chop(1);
    return QDir::toNativeSeparators(name);
}

bool isUserVolume(const QString &path)
{
    static const QLatin1StringView kParents[] = {
        QLatin1StringView("/Volumes/"),
        QLatin1StringView("/media/"),
        QLatin1StringView("/mnt/"),
        QLatin1StringView("/run/media/"),
    };
    return std::any_of(std::begin(kParents), std::end(kParents),
                       [&](QLatin1StringView parent) { return path.startsWith(parent); });
}

} // namespace

QList<TreeRoot> folderTreeRoots(platform::PlatformOs os, const platform::KnownFolders &known,
                                const QList<platform::VolumeInfo> &volumes,
                                const std::function<bool(const QString &path)> &folderExists)
{
    QList<TreeRoot> roots;
    const auto addKnown = [&](TreeRootKind kind, const QString &path) {
        if (!path.isEmpty() && folderExists(path))
            roots.append(TreeRoot{kind, cleanRoot(path), {}});
    };
    addKnown(TreeRootKind::Home, known.home);
    if (os == platform::PlatformOs::Windows) {
        addKnown(TreeRootKind::Desktop, known.desktop);
        addKnown(TreeRootKind::Documents, known.documents);
        addKnown(TreeRootKind::Downloads, known.downloads);
    }

    if (os == platform::PlatformOs::Windows) {
        QList<TreeRoot> drives;
        for (const platform::VolumeInfo &volume : volumes) {
            const QString path = cleanRoot(volume.rootPath);
            // Drive letters only ("C:/"); volumes mounted into a folder are reached through it.
            if (path.size() != 3 || !path[0].isLetter() || path[1] != QLatin1Char(':'))
                continue;
            const QString drive = driveName(path);
            const QString label = volume.label.isEmpty()
                                      ? drive
                                      : QStringLiteral("%1 (%2)").arg(volume.label, drive);
            drives.append(TreeRoot{TreeRootKind::Volume, path, label});
        }
        std::sort(drives.begin(), drives.end(), [](const TreeRoot &a, const TreeRoot &b) {
            return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
        });
        roots += drives;
        return roots;
    }

    roots.append(TreeRoot{TreeRootKind::Volume, QStringLiteral("/"), QStringLiteral("/")});
    QList<TreeRoot> mounted;
    for (const platform::VolumeInfo &volume : volumes) {
        const QString path = cleanRoot(volume.rootPath);
        if (!isUserVolume(path))
            continue;
        const QString label = volume.label.isEmpty() ? QFileInfo(path).fileName() : volume.label;
        mounted.append(TreeRoot{TreeRootKind::Volume, path, label});
    }
    std::sort(mounted.begin(), mounted.end(), [](const TreeRoot &a, const TreeRoot &b) {
        return a.path < b.path;
    });
    roots += mounted;
    return roots;
}

QList<TreeRoot> currentFolderTreeRoots()
{
    const platform::PlatformServices services = platform::PlatformServices::createForCurrentOs();
    return folderTreeRoots(services.os(), services.knownFolders().knownFolders(),
                           services.volumes().volumes(),
                           [](const QString &path) { return QFileInfo(path).isDir(); });
}

} // namespace duo::core

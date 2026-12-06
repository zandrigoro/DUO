#include "duo/core/tree/folder_tree_roots.h"

#include "duo/core/platform/platform_services.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace duo::core {

namespace {

// "X:" or "X:/" (any letter case; backslashes already turned into '/').
bool isDriveRoot(const QString &path)
{
    return (path.size() == 2 || (path.size() == 3 && path[2] == QLatin1Char('/')))
           && path[0].isLetter() && path[1] == QLatin1Char(':');
}

// The same result for a given `os` on every host: QDir's separator and drive handling follow
// the host OS (on Linux QDir::cleanPath("C:/") is "C:" and a backslash is a name character),
// so the Windows rules are applied here explicitly. A drive root becomes "X:/" with an upper
// case letter.
QString cleanRoot(const QString &path, platform::PlatformOs os)
{
    if (os != platform::PlatformOs::Windows)
        return QDir::cleanPath(path);
    QString clean = path;
    clean.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (isDriveRoot(clean))
        return clean.left(1).toUpper() + QStringLiteral(":/");
    clean = QDir::cleanPath(clean); // "/" separators only: the same on every host
    if (clean.size() >= 2 && clean[1] == QLatin1Char(':'))
        clean[0] = clean[0].toUpper();
    return clean;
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
            roots.append(TreeRoot{kind, cleanRoot(path, os), {}});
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
            const QString path = cleanRoot(volume.rootPath, os);
            // Drive letters only ("C:/"); volumes mounted into a folder are reached through it.
            if (!isDriveRoot(path))
                continue;
            const QString drive = path.left(2); // "C:"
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
        const QString path = cleanRoot(volume.rootPath, os);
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

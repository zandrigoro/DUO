#include "qt_known_folders_provider.h"

#include <QDir>
#include <QStandardPaths>

namespace duo::core::platform {

namespace {

QString location(QStandardPaths::StandardLocation type)
{
    const QString path = QStandardPaths::writableLocation(type);
    return path.isEmpty() ? QString() : QDir::cleanPath(path);
}

} // namespace

KnownFolders QtKnownFoldersProvider::knownFolders()
{
    KnownFolders folders;
    folders.home = QDir::cleanPath(QDir::homePath());
    folders.desktop = location(QStandardPaths::DesktopLocation);
    folders.documents = location(QStandardPaths::DocumentsLocation);
    folders.downloads = location(QStandardPaths::DownloadLocation);
    return folders;
}

} // namespace duo::core::platform

#pragma once

#include "duo/core/platform/platform_os.h"

#include <QMimeData>
#include <QString>
#include <QStringList>

#include <memory>

namespace duo::core::platform {

// Files on the clipboard: absolute paths with "/", and whether a paste moves them.
struct ClipboardFiles
{
    QStringList paths;
    bool cut = false;

    bool isEmpty() const { return paths.isEmpty(); }
};

// The files in the formats the file manager of `os` reads. The URLs on every OS, and copy or cut:
// - Windows: "Preferred DropEffect" (Explorer);
// - Linux: x-special/gnome-copied-files (GNOME Files and its relatives) and
//   application/x-kde-cutselection (Dolphin);
// - macOS: Finder knows no cut and gets a copy; a cut has a format that only DUO reads.
std::unique_ptr<QMimeData> makeClipboardFiles(const ClipboardFiles &files, PlatformOs os = currentOs());

// The files in `data`, from DUO or another program. Without a clear "cut" it is a copy. URLs that
// are no local files and whole drives are left out.
ClipboardFiles readClipboardFiles(const QMimeData &data, PlatformOs os = currentOs());

// `path` in double quotes, as a command line of `os` takes it. `path` is native already.
QString quotedPath(const QString &path, PlatformOs os = currentOs());

} // namespace duo::core::platform

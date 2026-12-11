#pragma once

#include "duo/core/platform/platform_os.h"

#include <QMimeData>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace duo::core::platform {

// Files on the clipboard: absolute paths with "/", and whether a paste moves them.
struct ClipboardFiles
{
    QStringList paths;
    bool cut = false;
    // Put there by DUO: how many of them are folders. Then all of them are in one folder.
    std::optional<qint64> folders = {};

    bool isEmpty() const { return paths.isEmpty(); }
};

// The files in the formats the file manager of `os` reads. The URLs on every OS, and copy or cut:
// - Windows: "Preferred DropEffect" (Explorer);
// - Linux: x-special/gnome-copied-files (GNOME Files and its relatives) and
//   application/x-kde-cutselection (Dolphin);
// - macOS: Finder knows no cut and gets a copy; a cut has a format that only DUO reads.
// readClipboardFiles() takes `files` back as they are, when the clipboard still has this object.
std::unique_ptr<QMimeData> makeClipboardFiles(const ClipboardFiles &files, PlatformOs os = currentOs());

// The same for a drag, without "Preferred DropEffect": Explorer would take it as the user's choice
// and copy where a drag on the same disk moves (task 031). The keys and the disks decide there.
std::unique_ptr<QMimeData> makeDraggedFiles(const ClipboardFiles &files, PlatformOs os = currentOs());

// The name under which the app gives the list of files as Windows has it (CF_HDROP, a DROPFILES
// block) from the clipboard or a drag of another program. Qt only makes URLs of it, which takes too
// long for 100,000 files (task 031).
inline constexpr char kWindowsFileList[] = "application/x-duo-windows-file-list";

// The folders `files` are in, each once, without a slash at the end (but "/" and "C:/").
QStringList foldersOf(const ClipboardFiles &files);

// The files in `data`, from DUO or another program. Without a clear "cut" it is a copy. URLs that
// are no local files and whole drives are left out.
ClipboardFiles readClipboardFiles(const QMimeData &data, PlatformOs os = currentOs());

// The list of the system that another program put in `data` (Windows), with its copy or cut, to read
// later with readClipboardBytes(): on another thread, as the QMimeData of the clipboard belongs to the
// window's thread (task 033). nullopt: `data` has no such list; readClipboardFiles() reads it.
struct ClipboardBytes
{
    QByteArray windowsList;
    bool cut = false;
};
std::optional<ClipboardBytes> clipboardBytes(const QMimeData &data, PlatformOs os = currentOs());
// The files in `bytes`, as readClipboardFiles() gives them. On any thread.
ClipboardFiles readClipboardBytes(const ClipboardBytes &bytes);

// `path` in double quotes, as a command line of `os` takes it. `path` is native already.
QString quotedPath(const QString &path, PlatformOs os = currentOs());

} // namespace duo::core::platform

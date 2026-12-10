#pragma once

#include <QDateTime>
#include <QDir>
#include <QDirListing>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStringList>
#include <QTimeZone>

#include "duo/core/platform/shortcut_file.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_types.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <vector>

namespace duo::core::transfers_detail {

// What the workers see in a folder. A Windows shortcut (.lnk) is an ordinary small file
// (020-fix-4), but QFileInfo describes the shortcut's target: isDir() and exists() are the
// target's, and each call reads the shortcut. So the Platform layer is asked first (task 029).

inline bool isShortcut(const QFileInfo &info)
{
    return platform::shortcutFile(info.absoluteFilePath()).has_value();
}

inline bool isLink(const QFileInfo &info)
{
    return !isShortcut(info) && (info.isSymbolicLink() || info.isJunction());
}

inline bool isFolder(const QFileInfo &info)
{
    return !isShortcut(info) && info.isDir();
}

// A folder to go into: never a link or a junction to one.
inline bool isRealFolder(const QFileInfo &info)
{
    return isFolder(info) && !isLink(info);
}

inline bool existsAt(const QFileInfo &info)
{
    return isShortcut(info) || info.exists() || isLink(info); // a broken link still takes the name
}

inline qint64 sizeOf(const QFileInfo &info)
{
    const std::optional<platform::ShortcutFile> shortcut = platform::shortcutFile(info.absoluteFilePath());
    return shortcut ? shortcut->size : info.size();
}

inline QDateTime modifiedUtcOf(const QFileInfo &info)
{
    const std::optional<platform::ShortcutFile> shortcut = platform::shortcutFile(info.absoluteFilePath());
    return shortcut ? shortcut->modifiedUtc : info.lastModified(QTimeZone::UTC);
}

// Everything in one folder, in no order. QDir and QDirIterator read every shortcut, and so
// download the ones that are only in the cloud (task 029); QDirListing does not.
inline QDirListing entriesOf(const QString &folder)
{
    // Broken links are in it too. IncludeBrokenSymlinks is for ExcludeOther, and reads shortcuts.
    return QDirListing(folder, QDirListing::IteratorFlag::IncludeHidden);
}

// Folders first, then by name.
inline QFileInfoList childrenOf(const QString &folder)
{
    struct Child
    {
        bool isFile;
        QString name;
        QFileInfo info;
    };
    std::vector<Child> children;
    for (const QDirListing::DirEntry &entry : entriesOf(folder)) {
        const QFileInfo info = entry.fileInfo();
        children.push_back({!isFolder(info), info.fileName(), info});
    }
    std::sort(children.begin(), children.end(), [](const Child &a, const Child &b) {
        return a.isFile != b.isFile ? b.isFile : a.name < b.name;
    });
    QFileInfoList files;
    files.reserve(static_cast<qsizetype>(children.size()));
    for (const Child &child : children)
        files.append(child.info);
    return files;
}

// Why the Trash does not take `info` with all its contents (never behind a link): TooLargeForTrash,
// PathTooLongForTrash, or nothing. `limit`: trashLimit() of its folder; a system without one takes
// everything. `goOn` is asked now and then; false stops the walk, and the answer is not "nothing".
inline std::optional<TransferErrorKind> whyNotToTrash(platform::TransferFileSystem &fs, const QFileInfo &info,
                                                      std::optional<qint64> limit,
                                                      const std::function<bool()> &goOn)
{
    if (!fs.trashTakesPath(info.absoluteFilePath()))
        return TransferErrorKind::PathTooLongForTrash;
    if (!limit || isLink(info))
        return std::nullopt;
    if (!isFolder(info))
        return sizeOf(info) <= *limit ? std::nullopt : std::optional(TransferErrorKind::TooLargeForTrash);
    qint64 bytes = 0;
    int steps = 0;
    QStringList folders{info.absoluteFilePath()};
    while (!folders.isEmpty()) {
        for (const QDirListing::DirEntry &found : entriesOf(folders.takeLast())) {
            const QFileInfo entry = found.fileInfo();
            if (isRealFolder(entry)) // its own length does not matter there, only that of the files
                folders.append(entry.absoluteFilePath());
            else if (!fs.trashTakesPath(entry.absoluteFilePath()))
                return TransferErrorKind::PathTooLongForTrash;
            else if (!isLink(entry))
                bytes += sizeOf(entry);
            if (bytes > *limit || (++steps % 1000 == 0 && !goOn()))
                return TransferErrorKind::TooLargeForTrash;
        }
    }
    return std::nullopt;
}

// The name a copy has in `folder` until it is complete: "<name>.duo-<random>.tmp". Of a long name
// only the beginning: no disk takes more than 255 characters, Linux 255 bytes (task 028).
inline QString temporaryPath(const QString &folder, QString name)
{
    const QString end =
        QStringLiteral(".duo-%1.tmp").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
    while (name.size() + end.size() > 255 || name.toUtf8().size() + end.size() > 255)
        name.chop(name.size() > 1 && name.back().isLowSurrogate() ? 2 : 1);
    return QDir(folder).filePath(name + end);
}

// Removes an unfinished copy. Returns its path when it is left: it cannot be removed, or its folder
// cannot be reached any more (`created`: the copy had been begun).
inline QString removeUnfinished(platform::TransferFileSystem &fs, const QString &temporary, bool created)
{
    const QFileInfo info(temporary);
    if (existsAt(info))
        return fs.removeFile(temporary, nullptr) ? QString() : temporary;
    return created && !QFileInfo(info.absolutePath()).isDir() ? temporary : QString();
}

} // namespace duo::core::transfers_detail

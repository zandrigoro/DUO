#pragma once

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStringList>
#include <QTimeZone>

#include "duo/core/platform/transfer_file_system.h"

#include <functional>

namespace duo::core::transfers_detail {

// What the workers see in a folder. A Windows shortcut (.lnk) is an ordinary small file
// (020-fix-4), but QFileInfo describes the shortcut's target: isDir() and exists() are the
// target's.

inline bool isLink(const QFileInfo &info)
{
    return info.isSymbolicLink() || info.isJunction();
}

inline bool isFolder(const QFileInfo &info)
{
    return info.isDir() && !info.isShortcut();
}

// A folder to go into: never a link or a junction to one.
inline bool isRealFolder(const QFileInfo &info)
{
    return isFolder(info) && !isLink(info);
}

inline bool existsAt(const QFileInfo &info)
{
    return info.exists() || isLink(info) || info.isShortcut(); // a broken link still takes the name
}

// The shortcut's own size and time are read from the open file.
inline qint64 sizeOf(const QFileInfo &info)
{
    if (!info.isShortcut())
        return info.size();
    QFile file(info.absoluteFilePath());
    return file.open(QIODevice::ReadOnly) ? file.size() : 0;
}

inline QDateTime modifiedUtcOf(const QFileInfo &info)
{
    if (!info.isShortcut())
        return info.lastModified(QTimeZone::UTC);
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.fileTime(QFileDevice::FileModificationTime).toTimeZone(QTimeZone::UTC);
}

inline QFileInfoList childrenOf(const QString &folder)
{
    return QDir(folder).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                                      QDir::Name | QDir::DirsFirst);
}

// `info` with all its contents (never behind a link) is at most `limit` bytes. `goOn` is asked now
// and then; false stops the walk, and the answer is no.
inline bool fitsIn(const QFileInfo &info, qint64 limit, const std::function<bool()> &goOn)
{
    if (isLink(info))
        return true;
    if (!isFolder(info))
        return sizeOf(info) <= limit;
    qint64 bytes = 0;
    int steps = 0;
    QStringList folders{info.absoluteFilePath()};
    while (!folders.isEmpty()) {
        QDirIterator it(folders.takeLast(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        while (it.hasNext()) {
            const QFileInfo entry = it.nextFileInfo();
            if (isRealFolder(entry))
                folders.append(entry.absoluteFilePath());
            else if (!isLink(entry))
                bytes += sizeOf(entry);
            if (bytes > limit)
                return false;
            if (++steps % 1000 == 0 && !goOn())
                return false;
        }
    }
    return true;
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

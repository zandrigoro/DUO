#pragma once

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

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

} // namespace duo::core::transfers_detail

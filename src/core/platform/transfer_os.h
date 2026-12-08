#pragma once

#include <QDateTime>
#include <QString>

// The OS-specific part of LocalTransferFileSystem: one implementation per OS
// (windows/windows_transfer_os.cpp, unix_transfer_os.cpp).
namespace duo::core::platform::transfer_os {

// Gives `target` the attributes of `source` (Windows: read-only, hidden, system, archive;
// Linux, macOS: the permissions). Best effort.
void copyAttributes(const QString &source, const QString &target);
// Sets the modification time of the folder `path`. Best effort.
void setFolderModificationTime(const QString &path, const QDateTime &time);
// Creates a symbolic link at `link` pointing to `linkTarget` (as written in the source link).
bool createSymbolicLink(const QString &linkTarget, const QString &link, bool toFolder,
                        QString *detail);
// Renames the file `from` to `to`, replacing `to` in one step.
bool replaceFile(const QString &from, const QString &to, QString *detail);
// Removes a file or a symbolic link, also a read-only one.
bool removeFile(const QString &path, QString *detail);

} // namespace duo::core::platform::transfer_os

#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

#include "duo/core/platform/transfer_file_system.h"

#include <optional>

// The OS-specific part of LocalTransferFileSystem: one implementation per OS
// (windows/windows_transfer_os.cpp; unix_transfer_os.cpp with linux_copy_file.cpp or
// macos_copy_file.cpp).
namespace duo::core::platform::transfer_os {

struct CopyOptions
{
    qint64 blockBytes = 0; // Linux; the calls of Windows and macOS have their own
    bool shareData = true; // the copy may share its data with the source, where the disk can
};

// TransferFileSystem::copyFile() with the copy calls of the OS. Windows: CopyFileEx, after a
// cloud-only file is downloaded. macOS: clonefile, then copyfile. Linux: FICLONE, then
// copy_file_range, then read and write, without the holes. `onBlock` may block (pause) or return
// false (cancel).
CopyResult copyFile(const QString &source, const QString &target, const CopyBlockCallback &onBlock,
                    const CopyOptions &options);
// TransferFileSystem::isCloudOnly() and cloudName(). Linux has no such mark: never.
bool isCloudOnly(const QString &path);
QString cloudName(const QString &path);
// Gives `target` the attributes of `source` (Windows: read-only, hidden, system, archive;
// Linux, macOS: the permissions; macOS: the extended attributes too). Best effort.
void copyAttributes(const QString &source, const QString &target);
// Sets the modification time of the folder `path`. Best effort.
void setFolderModificationTime(const QString &path, const QDateTime &time);
// Creates a symbolic link at `link` pointing to `linkTarget` (as written in the source link).
bool createSymbolicLink(const QString &linkTarget, const QString &link, bool toFolder,
                        QString *detail);
// Windows: creates at `link` a junction to the folder `linkTarget`. Elsewhere: false.
bool createJunction(const QString &linkTarget, const QString &link, QString *detail);
// The identity of the existing `path`, links followed.
std::optional<FileIdentity> fileIdentity(const QString &path);
// `path` with links, junctions, alias drives and letter case resolved; empty when it does not
// exist.
QString realPath(const QString &path);
// Renames `from` to `to` on one volume; never replaces: fails when `to` exists. A change of
// letter case only works on disks that ignore case too.
bool renameNoReplace(const QString &from, const QString &to, QString *detail);
// Renames the file `from` to `to`, replacing `to` in one step.
bool replaceFile(const QString &from, const QString &to, QString *detail);
// Removes a file or a symbolic link, also a read-only one.
bool removeFile(const QString &path, QString *detail);
// Removes an empty folder, also a read-only one (Windows: the attribute comes back when the
// folder still cannot go).
bool removeFolder(const QString &path, QString *detail);

// The disk of the existing folder `folder` has a Trash that QFile::moveToTrash can use
// (Windows: a fixed disk, not a removable or network one; macOS: a local volume; Linux: the
// home Trash on that device, or a top-level ".Trash-<uid>" that can be made).
bool hasTrash(const QString &folder);
// The most bytes one object may have to go to the Trash of the disk of `folder`: Windows deletes
// a larger one for good. Empty: no limit, or it is not known.
std::optional<qint64> trashLimit(const QString &folder);
// The Trash takes the length of `path`. Windows: the shell works with paths of at most 259
// characters, and takes a longer one by its 8.3 form, when the disk keeps such names.
bool trashTakesPath(const QString &path);
// The bytes in which the disk of `folder` gives out its space; 0 when unknown.
qint64 clusterBytes(const QString &folder);
// Qt and the shell reach `path` itself. False on Windows for a name with a dot or a space at its
// end, which both cut off: "a." would be "a", another file.
bool isTakenAsWritten(const QString &path);
// The file in which the Trash keeps the old place of its object `where` (Windows: "$I..." next to
// "$R..."; Linux: "info/<name>.trashinfo"). Empty: there is none (macOS), or `where` is in no Trash.
QString trashNoteOf(const QString &where);
// The disk of `folder` is a removable one. Only Windows tells (there such a disk has no
// Recycle Bin); Linux and macOS: false, removable disks have a Trash of their own.
bool isRemovable(const QString &folder);
// `path` itself may be moved or deleted now: not open in a program that does not share it
// (Windows), and the rights are there. `detail`: why not.
bool canRemove(const QString &path, QString *detail);
// `path` is a pipe, socket or device (lstat: not a regular file, folder or link), which is
// never opened. Windows: always false.
bool isSpecialFile(const QString &path);
// The system error codes whose texts mean `cause` (qt_error_string gives the text).
QList<int> errorCodes(SystemErrorCause cause);

} // namespace duo::core::platform::transfer_os

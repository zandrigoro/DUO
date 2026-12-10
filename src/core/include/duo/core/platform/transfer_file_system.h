#pragma once

#include <QString>

#include <functional>
#include <memory>
#include <optional>

namespace duo::core::platform {

// What copying the data of one file gave.
enum class CopyStatus {
    Copied,
    Cancelled,   // the block callback asked to stop; the target is left for the caller
    ReadFailed,  // the source could not be opened or read
    WriteFailed, // the target could not be created or written (no access, disk full)
};

// What a system error text means, as far as the window words it (task 021).
enum class SystemErrorCause {
    Other,
    NoAccess,
    InUse,
    DiskFull,
    BadName, // the disk does not take the name (task 028)
};

// Which names a disk takes (task 022).
enum class NameRules {
    Windows, // no < > : " / \ | ? *, no space or dot at the end, no CON, PRN, AUX, NUL, COM1...
    Unix,    // no "/" and no NUL character; at most 255 bytes of UTF-8
    MacOs,   // the same characters; at most 255 UTF-16 units, as on Windows
};

struct CopyResult
{
    CopyStatus status = CopyStatus::Copied;
    qint64 bytes = 0;       // bytes written
    qint64 sourceBytes = 0; // the size of the source when it was opened
    QString detail = {};    // the system's text for a failure
    bool created = false;   // the target was made, so a failed copy may have left it
};

// What makes a file or folder itself, whatever path reaches it (020-fix-9): Windows, the
// volume serial number and the file ID; Linux and macOS, st_dev and st_ino. Two paths with one
// identity are one object: "C:\A" and "c:\a", an alias drive, a junction or link to it.
struct FileIdentity
{
    quint64 volume = 0;
    quint64 high = 0;
    quint64 low = 0;

    bool operator==(const FileIdentity &) const = default;
};

// Called after each block with the bytes of that block; false stops the copy. Pause is a
// callback that does not return until the copy may go on.
// Called with 0 bytes now and then while nothing comes (a file is downloaded from the cloud).
using CopyBlockCallback = std::function<bool(qint64 bytes)>;

// The file system calls of the transfer queue (task 020). The engine is the same on every OS;
// what differs (attributes, links, replacing a file) is here.
class TransferFileSystem
{
public:
    virtual ~TransferFileSystem() = default;

    // The identity of the volume that holds the existing `path`: two paths with the same id
    // are on one volume (a move between them is a rename). Empty when unknown.
    virtual QString volumeId(const QString &path) = 0;
    // Bytes the current user may still write on the volume of `folder`; empty when unknown.
    virtual std::optional<qint64> freeBytes(const QString &folder) = 0;
    // The file system of the volume of `path` as the OS names it ("NTFS", "FAT32", "exFAT",
    // "vfat", "msdos", "ext4", "apfs"…); empty when unknown.
    virtual QString fileSystemType(const QString &path) = 0;
    // The identity of the existing `path`, links followed; empty when it cannot be read.
    virtual std::optional<FileIdentity> fileIdentity(const QString &path) = 0;
    // `path` with links, junctions, alias drives and letter case resolved, when it exists;
    // otherwise the clean absolute path.
    virtual QString realPath(const QString &path) = 0;

    // Copies the data of the file `source` into the new file `target` (it must not exist),
    // block by block, then gives `target` the modification time and the attributes of
    // `source` (Windows: read-only, hidden, system, archive; Linux, macOS: permissions; macOS
    // also the extended attributes: tags, comments, the quarantine flag). Where the disk can
    // share the data of two files, it is done in one step, as one block. Linux: holes stay holes.
    // On a failure or a stop, `target` may be left (the caller removes it).
    virtual CopyResult copyFile(const QString &source, const QString &target,
                                const CopyBlockCallback &onBlock) = 0;
    // Only the name, size and time of the file `path` are on this computer; reading it downloads it
    // (OneDrive, iCloud). Asks for its attributes, which downloads nothing (task 029).
    virtual bool isCloudOnly(const QString &path) = 0;
    // The cloud that keeps `path`: "OneDrive"; empty when unknown.
    virtual QString cloudName(const QString &path) = 0;
    // Creates the empty file `path`; never replaces: fails when it exists.
    virtual bool createFile(const QString &path, QString *detail) = 0;
    // Creates the folder `path` (its parent exists).
    virtual bool createFolder(const QString &path, QString *detail) = 0;
    // Gives the folder `target` the modification time and the attributes of `source` (macOS:
    // the extended ones too).
    virtual void copyFolderMetadata(const QString &source, const QString &target) = 0;
    // Creates at `link` a link with the same target as the link `source` (the link is copied,
    // never followed; a Windows junction stays a junction).
    virtual bool copySymbolicLink(const QString &source, const QString &link, QString *detail) = 0;
    // Renames `from` to `to` on the same volume; never replaces: fails when `to` exists. `to`
    // may be the same name in another letter case, also where the disk ignores case.
    virtual bool rename(const QString &from, const QString &to, QString *detail) = 0;
    // Renames the file `from` to `to` on the same volume, replacing the file `to` in one step.
    virtual bool replace(const QString &from, const QString &to, QString *detail) = 0;
    // Removes a file or a symbolic link (also a read-only one).
    virtual bool removeFile(const QString &path, QString *detail) = 0;
    // Removes an empty folder.
    virtual bool removeFolder(const QString &path, QString *detail) = 0;
    // The disk of the existing folder `folder` has a Trash (Recycle Bin), so a replaced file
    // can go there (design section 8). False: a replaced file is deleted for good.
    virtual bool hasTrash(const QString &folder) = 0;
    // The most bytes one object (a folder with all its contents) may have to go to the Trash of
    // the disk of `folder`; Windows deletes a larger one for good (task 028). Empty: no limit.
    virtual std::optional<qint64> trashLimit(const QString &folder) = 0;
    // The Trash takes an object with this path, for its length. False on Windows for a path of 260
    // characters or more without a shorter 8.3 form: many disks have none (028-fix-1).
    virtual bool trashTakesPath(const QString &path) = 0;
    // `path` can be handed to the Trash and to Qt: false on Windows when a name in it ends with a
    // dot or a space, which would be cut off, so another file would be meant.
    virtual bool isTakenAsWritten(const QString &path) = 0;
    // The disk of `folder` gives out its space in pieces of so many bytes; 0 when unknown.
    virtual qint64 clusterBytes(const QString &folder) = 0;
    // Moves the file, folder or link `path` (the link, never its target) to the Trash of its
    // disk; never deletes it for good instead (the caller has checked trashLimit(),
    // trashTakesPath() and isTakenAsWritten()). `where`: the path it has there, or empty when the system does not tell.
    virtual bool moveToTrash(const QString &path, QString *detail, QString *where) = 0;
    // Moves what moveToTrash() put at `where` out of the Trash to the free path `to` (its folder
    // exists, on the same disk); never replaces. The Trash no longer lists it.
    virtual bool restoreFromTrash(const QString &where, const QString &to, QString *detail) = 0;
    // `path` itself (not what is inside) may be moved or deleted now. False: `detail` says why
    // (open in another program, no access). Changes nothing.
    virtual bool canRemove(const QString &path, QString *detail) = 0;
    // The names the disk of the existing folder `folder` takes.
    virtual NameRules nameRules(const QString &folder) = 0;
    // The disk of the existing folder `folder` is a removable one (a USB stick).
    virtual bool isRemovable(const QString &folder) = 0;
    // `path` is a pipe, socket or device: never opened, never copied (020-fix-12).
    virtual bool isSpecialFile(const QString &path) = 0;
    // What the text of a failure (`detail` of the calls above) means.
    virtual SystemErrorCause errorCause(const QString &detail) = 0;
};

// The local disks of this OS. Virtual, so tests can put a fake volume boundary or a fake free
// space in front of it.
class LocalTransferFileSystem : public TransferFileSystem
{
public:
    static constexpr qint64 kDefaultBlockBytes = 1024 * 1024;

    // `shareData`: false: a copy never shares its data with the source, so it goes block by block
    // on every disk (the tests of pause and cancel need that).
    explicit LocalTransferFileSystem(qint64 blockBytes = kDefaultBlockBytes, bool shareData = true);

    QString volumeId(const QString &path) override;
    std::optional<qint64> freeBytes(const QString &folder) override;
    QString fileSystemType(const QString &path) override;
    std::optional<FileIdentity> fileIdentity(const QString &path) override;
    QString realPath(const QString &path) override;
    CopyResult copyFile(const QString &source, const QString &target,
                        const CopyBlockCallback &onBlock) override;
    bool isCloudOnly(const QString &path) override;
    QString cloudName(const QString &path) override;
    bool createFile(const QString &path, QString *detail) override;
    bool createFolder(const QString &path, QString *detail) override;
    void copyFolderMetadata(const QString &source, const QString &target) override;
    bool copySymbolicLink(const QString &source, const QString &link, QString *detail) override;
    bool rename(const QString &from, const QString &to, QString *detail) override;
    bool replace(const QString &from, const QString &to, QString *detail) override;
    bool removeFile(const QString &path, QString *detail) override;
    bool removeFolder(const QString &path, QString *detail) override;
    bool hasTrash(const QString &folder) override;
    std::optional<qint64> trashLimit(const QString &folder) override;
    bool trashTakesPath(const QString &path) override;
    bool isTakenAsWritten(const QString &path) override;
    qint64 clusterBytes(const QString &folder) override;
    bool moveToTrash(const QString &path, QString *detail, QString *where) override;
    bool restoreFromTrash(const QString &where, const QString &to, QString *detail) override;
    bool canRemove(const QString &path, QString *detail) override;
    NameRules nameRules(const QString &folder) override;
    bool isRemovable(const QString &folder) override;
    bool isSpecialFile(const QString &path) override;
    SystemErrorCause errorCause(const QString &detail) override;

private:
    qint64 m_blockBytes;
    bool m_shareData;
};

} // namespace duo::core::platform

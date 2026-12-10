#include "duo/core/platform/transfer_file_system.h"

#include "duo/core/platform/platform_os.h"
#include "transfer_os.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTimeZone>

#include <algorithm>
#include <vector>

namespace duo::core::platform {

LocalTransferFileSystem::LocalTransferFileSystem(qint64 blockBytes)
    : m_blockBytes(std::max<qint64>(blockBytes, 4096))
{
}

QString LocalTransferFileSystem::volumeId(const QString &path)
{
    const QStorageInfo storage(path);
    if (!storage.isValid())
        return {};
    return QString::fromUtf8(storage.device()) + QLatin1Char('|') + storage.rootPath();
}

std::optional<qint64> LocalTransferFileSystem::freeBytes(const QString &folder)
{
    const QStorageInfo storage(folder);
    if (!storage.isValid() || !storage.isReady())
        return std::nullopt;
    const qint64 free = storage.bytesAvailable();
    if (free < 0)
        return std::nullopt;
    return free;
}

QString LocalTransferFileSystem::fileSystemType(const QString &path)
{
    const QStorageInfo storage(path);
    if (!storage.isValid())
        return {};
    return QString::fromUtf8(storage.fileSystemType());
}

std::optional<FileIdentity> LocalTransferFileSystem::fileIdentity(const QString &path)
{
    return transfer_os::fileIdentity(path);
}

QString LocalTransferFileSystem::realPath(const QString &path)
{
    const QString real = transfer_os::realPath(path);
    return real.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : real;
}

CopyResult LocalTransferFileSystem::copyFile(const QString &source, const QString &target,
                                             const CopyBlockCallback &onBlock)
{
    if (std::optional<CopyResult> native = transfer_os::copyFileNative(source, target, onBlock))
        return *native;

    CopyResult result;
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        result.status = CopyStatus::ReadFailed;
        result.detail = in.errorString();
        return result;
    }
    result.sourceBytes = in.size();
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered)) {
        result.status = CopyStatus::WriteFailed;
        result.detail = out.errorString();
        return result;
    }

    result.created = true;

    const qint64 block = std::min<qint64>(m_blockBytes, std::max<qint64>(result.sourceBytes, 4096));
    std::vector<char> buffer(static_cast<std::size_t>(block));
    for (;;) {
        const qint64 read = in.read(buffer.data(), block);
        if (read < 0) {
            result.status = CopyStatus::ReadFailed;
            result.detail = in.errorString();
            return result;
        }
        if (read == 0)
            break;
        qint64 written = 0;
        while (written < read) {
            const qint64 n = out.write(buffer.data() + written, read - written);
            if (n <= 0) {
                result.status = CopyStatus::WriteFailed;
                result.detail = out.errorString();
                return result;
            }
            written += n;
        }
        result.bytes += read;
        if (onBlock && !onBlock(read)) {
            result.status = CopyStatus::Cancelled;
            return result;
        }
    }

    out.setFileTime(in.fileTime(QFileDevice::FileModificationTime),
                    QFileDevice::FileModificationTime);
    out.close();
    if (out.error() != QFileDevice::NoError) {
        result.status = CopyStatus::WriteFailed;
        result.detail = out.errorString();
        return result;
    }
    in.close();
    transfer_os::copyAttributes(source, target);
    return result;
}

bool LocalTransferFileSystem::createFile(const QString &path, QString *detail)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return true;
    if (detail)
        *detail = file.errorString();
    return false;
}

bool LocalTransferFileSystem::createFolder(const QString &path, QString *detail)
{
    if (QDir().mkdir(path))
        return true;
    if (detail)
        *detail = qt_error_string();
    return false;
}

void LocalTransferFileSystem::copyFolderMetadata(const QString &source, const QString &target)
{
    transfer_os::copyAttributes(source, target);
    transfer_os::setFolderModificationTime(target, QFileInfo(source).lastModified(QTimeZone::UTC));
}

bool LocalTransferFileSystem::copySymbolicLink(const QString &source, const QString &link,
                                               QString *detail)
{
    const QFileInfo info(source);
    if (info.isJunction()) // never turned into a symbolic link, which needs more rights
        return transfer_os::createJunction(info.junctionTarget(), link, detail);
    const QString linkTarget = info.readSymLink();
    if (linkTarget.isEmpty()) {
        if (detail)
            detail->clear();
        return false;
    }
    return transfer_os::createSymbolicLink(linkTarget, link, info.isDir(), detail);
}

bool LocalTransferFileSystem::rename(const QString &from, const QString &to, QString *detail)
{
    return transfer_os::renameNoReplace(from, to, detail);
}

bool LocalTransferFileSystem::replace(const QString &from, const QString &to, QString *detail)
{
    return transfer_os::replaceFile(from, to, detail);
}

bool LocalTransferFileSystem::removeFile(const QString &path, QString *detail)
{
    return transfer_os::removeFile(path, detail);
}

bool LocalTransferFileSystem::removeFolder(const QString &path, QString *detail)
{
    return transfer_os::removeFolder(path, detail);
}

bool LocalTransferFileSystem::hasTrash(const QString &folder)
{
    return transfer_os::hasTrash(folder);
}

std::optional<qint64> LocalTransferFileSystem::trashLimit(const QString &folder)
{
    return transfer_os::trashLimit(folder);
}

bool LocalTransferFileSystem::trashTakesPath(const QString &path)
{
    return transfer_os::trashTakesPath(path);
}

bool LocalTransferFileSystem::isTakenAsWritten(const QString &path)
{
    return transfer_os::isTakenAsWritten(path);
}

qint64 LocalTransferFileSystem::clusterBytes(const QString &folder)
{
    return transfer_os::clusterBytes(folder);
}

bool LocalTransferFileSystem::moveToTrash(const QString &path, QString *detail, QString *where)
{
    // Qt's call is the system's own: the shell's recycle operation on Windows, NSFileManager
    // trashItemAtURL on macOS, the freedesktop.org Trash on Linux. On Windows the shell
    // deletes a file that is too large for the bin for good and Qt calls it done (seen on CI,
    // 028-fix-1): the callers check trashLimit() first.
    QFile file(path);
    if (file.moveToTrash()) {
        if (where) // the file now has its name in the Trash
            *where = file.fileName() == path ? QString() : file.fileName();
        return true;
    }
    if (detail)
        *detail = file.errorString();
    return false;
}

bool LocalTransferFileSystem::restoreFromTrash(const QString &where, const QString &to, QString *detail)
{
    if (!rename(where, to, detail))
        return false;
    const QString note = transfer_os::trashNoteOf(where);
    if (!note.isEmpty())
        transfer_os::removeFile(note, nullptr);
    return true;
}

bool LocalTransferFileSystem::canRemove(const QString &path, QString *detail)
{
    return transfer_os::canRemove(path, detail);
}

NameRules LocalTransferFileSystem::nameRules(const QString &folder)
{
    if (currentOs() == PlatformOs::Windows)
        return NameRules::Windows;
    // FAT and exFAT (USB sticks, cards) refuse the same characters on Linux and macOS; a name that
    // NTFS takes there could not be opened on Windows. "fuseblk": NTFS or exFAT through FUSE.
    static const QStringList windowsDisks{QStringLiteral("vfat"), QStringLiteral("msdos"),
                                          QStringLiteral("exfat"), QStringLiteral("ntfs"),
                                          QStringLiteral("ntfs3"), QStringLiteral("fuseblk")};
    if (windowsDisks.contains(fileSystemType(folder).toLower()))
        return NameRules::Windows;
    return currentOs() == PlatformOs::MacOS ? NameRules::MacOs : NameRules::Unix;
}

bool LocalTransferFileSystem::isRemovable(const QString &folder)
{
    return transfer_os::isRemovable(folder);
}

SystemErrorCause LocalTransferFileSystem::errorCause(const QString &detail)
{
    // The calls above hand over the system's text (qt_error_string, in the system language),
    // so it is compared with the texts of the codes that matter.
    const QString text = detail.trimmed();
    if (text.isEmpty())
        return SystemErrorCause::Other;
    for (const SystemErrorCause cause :
         {SystemErrorCause::NoAccess, SystemErrorCause::InUse, SystemErrorCause::DiskFull,
          SystemErrorCause::BadName}) {
        const QList<int> codes = transfer_os::errorCodes(cause);
        for (const int code : codes) {
            if (qt_error_string(code).trimmed() == text)
                return cause;
        }
    }
    return SystemErrorCause::Other;
}

bool LocalTransferFileSystem::isSpecialFile(const QString &path)
{
    return transfer_os::isSpecialFile(path);
}

} // namespace duo::core::platform

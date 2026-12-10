#include "transfer_os.h"

#include "duo/core/platform/shortcut_file.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <copyfile.h>
#include <sys/mount.h>
#include <sys/param.h>
#endif

namespace duo::core::platform {

std::optional<ShortcutFile> shortcutFile(const QString &)
{
    return std::nullopt; // ".lnk" is a name like any other here
}

} // namespace duo::core::platform

namespace duo::core::platform::transfer_os {

namespace {

void setDetail(QString *detail)
{
    if (detail)
        *detail = qt_error_string(errno);
}

// Renames and never replaces, in one step where the system can do that.
bool renameExclusive(const QByteArray &from, const QByteArray &to)
{
#if defined(__APPLE__)
    if (::renamex_np(from.constData(), to.constData(), RENAME_EXCL) == 0)
        return true;
    if (errno != ENOTSUP && errno != EINVAL)
        return false;
#else
    if (::renameat2(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE) == 0)
        return true;
    if (errno != ENOSYS && errno != EINVAL)
        return false;
#endif
    // A file system without it: look first.
    struct stat there{};
    if (::lstat(to.constData(), &there) == 0) {
        errno = EEXIST;
        return false;
    }
    return ::rename(from.constData(), to.constData()) == 0;
}

} // namespace

void copyAttributes(const QString &source, const QString &target)
{
    struct stat from{};
    if (::lstat(QFile::encodeName(source).constData(), &from) != 0)
        return;
#if defined(__APPLE__)
    // The tags and comments of a folder; not its access list: that of "Documents" forbids to delete it.
    ::copyfile(QFile::encodeName(source).constData(), QFile::encodeName(target).constData(), nullptr,
               COPYFILE_XATTR | COPYFILE_NOFOLLOW);
#endif
    ::chmod(QFile::encodeName(target).constData(), from.st_mode & 07777);
}

void setFolderModificationTime(const QString &path, const QDateTime &time)
{
    if (!time.isValid())
        return;
    const qint64 ms = time.toMSecsSinceEpoch();
    struct timespec times[2];
    times[0].tv_sec = 0;
    times[0].tv_nsec = UTIME_OMIT; // the access time stays
    times[1].tv_sec = static_cast<time_t>(ms / 1000);
    times[1].tv_nsec = static_cast<long>((ms % 1000) * 1000000);
    ::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0);
}

bool createSymbolicLink(const QString &linkTarget, const QString &link, bool toFolder,
                        QString *detail)
{
    Q_UNUSED(toFolder);
    if (::symlink(QFile::encodeName(linkTarget).constData(), QFile::encodeName(link).constData())
        == 0)
        return true;
    setDetail(detail);
    return false;
}

bool createJunction(const QString &, const QString &, QString *detail)
{
    if (detail)
        detail->clear(); // junctions are a Windows thing
    return false;
}

std::optional<FileIdentity> fileIdentity(const QString &path)
{
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0)
        return std::nullopt;
    FileIdentity identity;
    identity.volume = static_cast<quint64>(info.st_dev);
    identity.low = static_cast<quint64>(info.st_ino);
    return identity;
}

QString realPath(const QString &path)
{
    return QFileInfo(path).canonicalFilePath(); // empty when it does not exist
}

bool renameNoReplace(const QString &from, const QString &to, QString *detail)
{
    // The system's own call, not QDir::rename: that one refuses a broken link.
    const QByteArray source = QFile::encodeName(from);
    const QByteArray target = QFile::encodeName(to);
    if (renameExclusive(source, target))
        return true;
    struct stat a{};
    struct stat b{};
    if (errno == EEXIST && QFileInfo(from).path() == QFileInfo(to).path()
        && ::lstat(source.constData(), &a) == 0 && ::lstat(target.constData(), &b) == 0
        && a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
        // "photo.jpg" to "Photo.jpg" on a disk that ignores case: the new name is there
        // already, as this very file. Through a third name; back when the second step fails.
        const QByteArray between = QFile::encodeName(
            QFileInfo(from).path()
            + QStringLiteral("/.duo-%1.tmp").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')));
        if (renameExclusive(source, between)) {
            if (renameExclusive(between, target))
                return true;
            const int error = errno;
            renameExclusive(between, source);
            errno = error;
        }
    } else if (errno != EEXIST && ::lstat(target.constData(), &b) == 0) {
        errno = EEXIST;
    }
    setDetail(detail);
    return false;
}

bool replaceFile(const QString &from, const QString &to, QString *detail)
{
    if (::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0)
        return true;
    setDetail(detail);
    return false;
}

bool removeFile(const QString &path, QString *detail)
{
    if (::unlink(QFile::encodeName(path).constData()) == 0)
        return true;
    setDetail(detail);
    return false;
}

bool removeFolder(const QString &path, QString *detail)
{
    if (::rmdir(QFile::encodeName(path).constData()) == 0)
        return true;
    setDetail(detail);
    return false;
}

bool canRemove(const QString &path, QString *detail)
{
    const QFileInfo info(path);
    struct stat itself{};
    // Removing a name is a change of its folder; an open file does not stand in the way.
    if (::lstat(QFile::encodeName(path).constData(), &itself) == 0
        && ::access(QFile::encodeName(info.absolutePath()).constData(), W_OK | X_OK) == 0)
        return true;
    setDetail(detail);
    return false;
}

bool hasTrash(const QString &folder)
{
#if defined(__APPLE__)
    // Local volumes have a Trash (the home one, or ".Trashes" on the volume); network
    // volumes have none.
    struct statfs info{};
    if (::statfs(QFile::encodeName(folder).constData(), &info) != 0)
        return false;
    return (info.f_flags & MNT_LOCAL) != 0;
#else
    // The freedesktop.org Trash, as QFile::moveToTrash uses it: the home Trash for the home
    // device; elsewhere "$topdir/.Trash/$uid" or "$topdir/.Trash-$uid", made when the top
    // folder of the mount can be written.
    struct stat target{};
    if (::stat(QFile::encodeName(folder).constData(), &target) != 0)
        return false;
    struct stat home{};
    if (::stat(QFile::encodeName(QDir::homePath()).constData(), &home) == 0
        && home.st_dev == target.st_dev)
        return true;
    QString top = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    for (;;) {
        const QString parent = QFileInfo(top).absolutePath();
        struct stat up{};
        if (parent == top || ::stat(QFile::encodeName(parent).constData(), &up) != 0
            || up.st_dev != target.st_dev)
            break;
        top = parent;
    }
    const QString own = top + QStringLiteral("/.Trash-") + QString::number(::getuid());
    if (QFileInfo(own).isDir())
        return ::access(QFile::encodeName(own).constData(), W_OK) == 0;
    const QString shared = top + QStringLiteral("/.Trash/") + QString::number(::getuid());
    if (QFileInfo(shared).isDir())
        return ::access(QFile::encodeName(shared).constData(), W_OK) == 0;
    return ::access(QFile::encodeName(top).constData(), W_OK) == 0;
#endif
}

std::optional<qint64> trashLimit(const QString &)
{
    // Neither the freedesktop.org Trash nor the one of macOS has a size: an object is renamed into
    // it, or stays where it is when that cannot be done.
    return std::nullopt;
}

bool trashTakesPath(const QString &)
{
    return true;
}

qint64 clusterBytes(const QString &folder)
{
    struct statvfs info{};
    if (::statvfs(QFile::encodeName(folder).constData(), &info) != 0)
        return 0;
    return static_cast<qint64>(info.f_frsize);
}

bool isTakenAsWritten(const QString &)
{
    return true;
}

QString trashNoteOf(const QString &where)
{
    const QFileInfo info(where);
    const QFileInfo folder(info.absolutePath());
    if (folder.fileName() != QLatin1String("files"))
        return {};
    const QString note =
        folder.absolutePath() + QLatin1String("/info/") + info.fileName() + QLatin1String(".trashinfo");
    return QFileInfo::exists(note) ? note : QString();
}

bool isRemovable(const QString &)
{
    return false; // a removable disk has a Trash of its own here
}

QList<int> errorCodes(SystemErrorCause cause)
{
    switch (cause) {
    case SystemErrorCause::NoAccess:
        return {EACCES, EPERM};
    case SystemErrorCause::InUse:
        return {EBUSY, ETXTBSY};
    case SystemErrorCause::DiskFull:
        return {ENOSPC, EDQUOT};
    case SystemErrorCause::BadName:
        return {ENAMETOOLONG, EILSEQ};
    case SystemErrorCause::Other:
        break;
    }
    return {};
}

bool isSpecialFile(const QString &path)
{
    struct stat info{};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0)
        return false;
    return !S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode) && !S_ISLNK(info.st_mode);
}

} // namespace duo::core::platform::transfer_os

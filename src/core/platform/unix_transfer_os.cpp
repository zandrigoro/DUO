#include "transfer_os.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <sys/mount.h>
#include <sys/param.h>
#endif

namespace duo::core::platform::transfer_os {

namespace {

void setDetail(QString *detail)
{
    if (detail)
        *detail = qt_error_string(errno);
}

} // namespace

std::optional<CopyResult> copyFileNative(const QString &, const QString &,
                                         const CopyBlockCallback &)
{
    return std::nullopt;
}

void copyAttributes(const QString &source, const QString &target)
{
    struct stat from{};
    if (::lstat(QFile::encodeName(source).constData(), &from) != 0)
        return;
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
    // QDir::rename never copies and never replaces (renameat2 / renamex_np where there is one).
    if (QDir().rename(from, to))
        return true;
    if (detail)
        *detail = qt_error_string(errno);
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

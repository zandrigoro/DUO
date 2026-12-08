#include "transfer_os.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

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

} // namespace duo::core::platform::transfer_os

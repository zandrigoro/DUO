#include "transfer_os.h"

#include <QDir>
#include <QFile>

#include <cerrno>
#include <copyfile.h>
#include <sys/clonefile.h>
#include <sys/stat.h>
#include <unistd.h>

namespace duo::core::platform::transfer_os {

namespace {

#ifndef SF_DATALESS
constexpr unsigned int SF_DATALESS = 0x40000000;
#endif

struct Progress
{
    const CopyBlockCallback *onBlock = nullptr;
    qint64 reported = 0;
    bool cancelled = false;
};

int onCopy(int what, int stage, copyfile_state_t state, const char *, const char *, void *context)
{
    auto *progress = static_cast<Progress *>(context);
    if (stage == COPYFILE_ERR)
        return COPYFILE_QUIT;
    off_t copied = 0;
    if (what != COPYFILE_COPY_DATA || ::copyfile_state_get(state, COPYFILE_STATE_COPIED, &copied) != 0)
        return COPYFILE_CONTINUE;
    const qint64 bytes = copied - progress->reported;
    if (bytes <= 0)
        return COPYFILE_CONTINUE;
    progress->reported = copied;
    if (!*progress->onBlock || (*progress->onBlock)(bytes))
        return COPYFILE_CONTINUE;
    progress->cancelled = true;
    return COPYFILE_QUIT;
}

// The data in blocks with `onBlock`, then the extended attributes, the access list, the times and
// the permissions.
bool copyInBlocks(const QByteArray &from, const QByteArray &to, Progress &progress)
{
    const copyfile_state_t state = ::copyfile_state_alloc();
    if (!state)
        return false;
    ::copyfile_state_set(state, COPYFILE_STATE_STATUS_CB, reinterpret_cast<const void *>(&onCopy));
    ::copyfile_state_set(state, COPYFILE_STATE_STATUS_CTX, &progress);
    const bool ok = ::copyfile(from.constData(), to.constData(), state,
                               COPYFILE_DATA | COPYFILE_XATTR | COPYFILE_SECURITY | COPYFILE_EXCL)
                    == 0;
    const int error = errno;
    ::copyfile_state_free(state);
    errno = error;
    return ok && !progress.cancelled;
}

} // namespace

CopyResult copyFile(const QString &source, const QString &target, const CopyBlockCallback &onBlock,
                    const CopyOptions &options)
{
    CopyResult result;
    const QByteArray from = QFile::encodeName(source);
    const QByteArray to = QFile::encodeName(target);
    struct stat info{};
    if (::stat(from.constData(), &info) != 0) {
        result.status = CopyStatus::ReadFailed;
        result.detail = qt_error_string(errno);
        return result;
    }
    result.sourceBytes = info.st_size;

    // APFS: the copy shares the data until one of the two is changed; everything else comes with it.
    // Not for a file in the cloud: the copy must have the data itself.
    Progress progress;
    progress.onBlock = &onBlock;
    const bool shared = options.shareData && !(info.st_flags & SF_DATALESS)
                        && ::clonefile(from.constData(), to.constData(), 0) == 0;
    if (!shared && !copyInBlocks(from, to, progress)) {
        const int error = errno;
        struct stat left{};
        result.bytes = progress.reported;
        result.created = progress.reported > 0 || ::lstat(to.constData(), &left) == 0;
        if (progress.cancelled) {
            result.status = CopyStatus::Cancelled;
            return result;
        }
        result.detail = qt_error_string(error);
        result.status = ::access(from.constData(), R_OK) == 0 ? CopyStatus::WriteFailed : CopyStatus::ReadFailed;
        return result;
    }
    result.created = true;

    struct stat copy{};
    if (::lstat(to.constData(), &copy) != 0) {
        result.status = CopyStatus::WriteFailed;
        result.detail = qt_error_string(errno);
        return result;
    }
    result.bytes = copy.st_size;
    // "Locked" in Finder: such a copy could not get its name. It is not locked, as before task 029.
    constexpr unsigned int kLocked = UF_IMMUTABLE | UF_APPEND;
    if (copy.st_flags & kLocked)
        ::lchflags(to.constData(), copy.st_flags & ~kLocked);
    if (shared && onBlock && !onBlock(result.bytes))
        result.status = CopyStatus::Cancelled;
    return result;
}

bool isCloudOnly(const QString &path)
{
    struct stat info{};
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISREG(info.st_mode)
           && (info.st_flags & SF_DATALESS);
}

QString cloudName(const QString &path)
{
    // "~/Library/CloudStorage/OneDrive-Personal/..." (also Dropbox, GoogleDrive-<account>).
    const QString library = QDir::homePath() + QStringLiteral("/Library/");
    const QString others = library + QStringLiteral("CloudStorage/");
    if (path.startsWith(others))
        return path.mid(others.size()).section(QLatin1Char('/'), 0, 0).section(QLatin1Char('-'), 0, 0);
    // iCloud Drive; "Desktop" and "Documents" may be in it too and have no path that says so.
    return path.startsWith(library + QStringLiteral("Mobile Documents/")) ? QStringLiteral("iCloud") : QString();
}

} // namespace duo::core::platform::transfer_os

#include "transfer_os.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace duo::core::platform::transfer_os {

namespace {

class Descriptor
{
public:
    explicit Descriptor(int descriptor) : m_descriptor(descriptor) {}
    ~Descriptor() { close(); }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;

    operator int() const { return m_descriptor; }
    // A network disk may report a failed write only here.
    bool close()
    {
        const int descriptor = std::exchange(m_descriptor, -1);
        return descriptor < 0 || ::close(descriptor) == 0;
    }

private:
    int m_descriptor;
};

// Calls `work` again when a signal interrupted it.
template<typename Work>
auto uninterrupted(const Work &work)
{
    auto result = work();
    while (result < 0 && errno == EINTR)
        result = work();
    return result;
}

// Copies the data of one file, at the same places in both.
class DataCopy
{
public:
    DataCopy(int in, int out, qint64 blockBytes)
        : m_in(in)
        , m_out(out)
        , m_blockBytes(blockBytes)
    {
    }

    enum class Side { Read, Write };
    Side failedSide() const { return m_failed; }

    // The bytes copied at `at`: at most `length`, 0 at the end of the file, -1 for a failure (errno).
    qint64 copyBlock(qint64 at, qint64 length)
    {
        length = std::min(length, m_blockBytes);
        if (m_inKernel) {
            off_t from = at;
            off_t to = at;
            const ssize_t copied = uninterrupted([&] {
                return ::copy_file_range(m_in, &from, m_out, &to, static_cast<std::size_t>(length), 0);
            });
            if (copied > 0)
                return copied;
            // Not between these two disks, or a real failure: reading and writing tells which.
            m_inKernel = false;
        }
        m_buffer.resize(static_cast<std::size_t>(m_blockBytes));
        const ssize_t read = uninterrupted(
            [&] { return ::pread(m_in, m_buffer.data(), static_cast<std::size_t>(length), at); });
        if (read < 0)
            m_failed = Side::Read;
        for (ssize_t written = 0; written < read;) {
            const ssize_t n = uninterrupted([&] {
                return ::pwrite(m_out, m_buffer.data() + written, static_cast<std::size_t>(read - written),
                                at + written);
            });
            if (n <= 0) {
                if (n == 0)
                    errno = ENOSPC;
                m_failed = Side::Write;
                return -1;
            }
            written += n;
        }
        return read;
    }

private:
    int m_in;
    int m_out;
    qint64 m_blockBytes;
    bool m_inKernel = true;
    std::vector<char> m_buffer;
    Side m_failed = Side::Read;
};

} // namespace

CopyResult copyFile(const QString &source, const QString &target, const CopyBlockCallback &onBlock,
                    const CopyOptions &options)
{
    CopyResult result;
    const auto failed = [&result](CopyStatus status) {
        result.detail = qt_error_string(errno);
        result.status = status;
        return result;
    };
    // False: cancelled.
    const auto report = [&result, &onBlock](qint64 bytes) {
        result.bytes += bytes;
        if (!onBlock || onBlock(bytes))
            return true;
        result.status = CopyStatus::Cancelled;
        return false;
    };

    Descriptor in(uninterrupted([&] { return ::open(QFile::encodeName(source).constData(), O_RDONLY | O_CLOEXEC); }));
    struct stat from{};
    if (in < 0 || ::fstat(in, &from) != 0)
        return failed(CopyStatus::ReadFailed);
    if (S_ISDIR(from.st_mode)) {
        errno = EISDIR;
        return failed(CopyStatus::ReadFailed);
    }
    const qint64 size = from.st_size;
    result.sourceBytes = size;
    // For the user alone until it has the permissions of the source.
    Descriptor out(uninterrupted([&] {
        return ::open(QFile::encodeName(target).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                      S_IRUSR | S_IWUSR);
    }));
    if (out < 0)
        return failed(CopyStatus::WriteFailed);
    result.created = true;

    // Btrfs, XFS: the copy shares the data until one of the two is changed. No time, no space.
    if (options.shareData && size > 0 && ::ioctl(out, FICLONE, static_cast<int>(in)) == 0) {
        if (!report(size))
            return result;
    } else {
        DataCopy data(in, out, options.blockBytes);
        bool knowsHoles = true;
        bool endsWithHole = false;
        qint64 at = 0;
        while (at < size) {
            // From `at` to `begin` is a hole, from there to `end` is data.
            qint64 begin = at;
            qint64 end = size;
            if (knowsHoles) {
                begin = ::lseek(in, at, SEEK_DATA);
                if (begin < 0 && errno == ENXIO) {
                    begin = size; // no data any more
                } else if (begin < 0) {
                    knowsHoles = false;
                    begin = at;
                } else if (const qint64 hole = ::lseek(in, begin, SEEK_HOLE); hole > begin) {
                    end = std::min(hole, size);
                }
                begin = std::min(begin, size);
            }
            endsWithHole = begin > at;
            if (endsWithHole && !report(begin - at))
                return result;
            at = begin;
            while (at < end) {
                const qint64 copied = data.copyBlock(at, end - at);
                if (copied < 0)
                    return failed(data.failedSide() == DataCopy::Side::Read ? CopyStatus::ReadFailed
                                                                           : CopyStatus::WriteFailed);
                if (copied == 0) // it became shorter: the sizes will not match
                    return result;
                at += copied;
                endsWithHole = false;
                if (!report(copied))
                    return result;
            }
        }
        if (endsWithHole && uninterrupted([&] { return ::ftruncate(out, size); }) != 0)
            return failed(CopyStatus::WriteFailed);
    }

    // Changed meanwhile, or a file that does not tell its size (/proc): the sizes must not match.
    struct stat now{};
    char more = 0;
    if (::fstat(in, &now) == 0 && now.st_size != size)
        result.bytes = now.st_size;
    else if (uninterrupted([&] { return ::pread(in, &more, 1, size); }) > 0)
        result.bytes = size + 1;

    struct timespec times[2];
    times[0].tv_sec = 0;
    times[0].tv_nsec = UTIME_OMIT; // the access time stays
    times[1] = from.st_mtim;
    ::futimens(out, times);
    ::fchmod(out, from.st_mode & 07777);
    if (!out.close())
        return failed(CopyStatus::WriteFailed);
    return result;
}

bool isCloudOnly(const QString &)
{
    return false;
}

QString cloudName(const QString &)
{
    return {};
}

} // namespace duo::core::platform::transfer_os

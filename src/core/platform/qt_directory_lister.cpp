#include "duo/core/platform/directory_lister.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

#include <utility>

#include <sys/stat.h>

namespace duo::core::platform {

namespace {

// The mode's permission bits (0777 at most). Asked one by one: permissions() would also
// ask for the current user's permissions, which costs extra system calls per file.
quint16 unixPermissionBits(const QFileInfo &info)
{
    static constexpr std::pair<QFileDevice::Permission, quint16> kBits[] = {
        {QFileDevice::ReadOwner, 0400}, {QFileDevice::WriteOwner, 0200},
        {QFileDevice::ExeOwner, 0100},  {QFileDevice::ReadGroup, 0040},
        {QFileDevice::WriteGroup, 0020}, {QFileDevice::ExeGroup, 0010},
        {QFileDevice::ReadOther, 0004}, {QFileDevice::WriteOther, 0002},
        {QFileDevice::ExeOther, 0001},
    };
    quint16 bits = 0;
    for (const auto &[permission, bit] : kBits) {
        if (info.permission(permission))
            bits |= bit;
    }
    return bits;
}

} // namespace

ListOutcome listDirectory(const QString &path, QList<FolderItem> &items, int batchSize,
                          const std::function<bool(qsizetype)> &onBatch)
{
    const qsizetype before = items.size();
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();

        FolderItem item;
        item.name = info.fileName();
        item.isFolder = info.isDir();
        // This lister runs on Linux and macOS, where a leading dot means hidden. The dot is
        // checked here too: on macOS the QFileInfo that QDirIterator gives reported a dot
        // file as not hidden (CI, task 008-fix-1); a QFileInfo made from the path did not.
        item.isHidden = info.isHidden() || item.name.startsWith(QLatin1Char('.'));
        item.isSymbolicLink = info.isSymbolicLink(); // not a macOS Finder alias
        if (!item.isFolder)
            item.size = info.size();
        // Asked in UTC directly: lastModified().toUTC() goes through the local time zone and
        // made reading 100,000 entries about 5 times slower.
        item.lastModifiedUtc = info.lastModified(QTimeZone::UTC);
        // From the same stat (statx on Linux): birth time where the file system keeps it,
        // else invalid (shown empty).
        item.createdUtc = info.birthTime(QTimeZone::UTC);
        item.lastAccessUtc = info.lastRead(QTimeZone::UTC);
        item.attributes.kind = ItemAttributes::Kind::Unix;
        item.attributes.bits = unixPermissionBits(info);
        items.append(std::move(item));

        if (items.size() % batchSize == 0 && onBatch && onBatch(items.size()))
            return ListOutcome::Stopped;
    }
    // QDirIterator gives a folder it cannot open as an empty one: tell them apart, as the Windows lister does
    // (the search counts the folders it could not read; task 035). Only when nothing came, so a folder with
    // entries costs no extra call.
    if (items.size() == before) {
        const QFileInfo folder(path);
        if (!folder.exists() || !folder.isDir())
            return ListOutcome::NotFound;
        if (!folder.isReadable())
            return ListOutcome::AccessDenied;
    }
    return ListOutcome::Done;
}

std::optional<quint64> folderDeviceId(const QString &path)
{
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0)
        return std::nullopt;
    return static_cast<quint64>(info.st_dev);
}

} // namespace duo::core::platform

#include "duo/core/folders/local_folder_source.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QPromise>

#include <memory>

namespace duo::core {

namespace {

// Runs on a worker thread. Returns nothing when canceled.
std::optional<FolderReadResult> readDirectory(QPromise<FolderReadResult> &promise,
                                              const QString &path,
                                              const LocalFolderSource::BatchObserver &observer)
{
    if (promise.isCanceled())
        return std::nullopt;

    const QFileInfo folder(path);
    if (!folder.exists() || !folder.isDir())
        return FolderReadResult::unavailable(UnavailableReason::NotFound);
    if (!folder.isReadable())
        return FolderReadResult::unavailable(UnavailableReason::AccessDenied);

    QList<FolderItem> items;
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();

        FolderItem item;
        item.name = info.fileName();
        item.isFolder = info.isDir();
        item.isHidden = info.isHidden();
        item.isSymbolicLink = info.isSymLink();
        if (!item.isFolder)
            item.size = info.size();
        item.lastModifiedUtc = info.lastModified().toUTC();
        items.append(std::move(item));

        if (items.size() % LocalFolderSource::kBatchSize == 0) {
            if (observer)
                observer(items.size());
            if (promise.isCanceled())
                return std::nullopt;
        }
    }

    // The folder may have vanished while it was read.
    if (!QFileInfo::exists(path))
        return FolderReadResult::unavailable(UnavailableReason::NotFound);
    return FolderReadResult::items(std::move(items));
}

} // namespace

LocalFolderSource::LocalFolderSource(FolderTarget target, QThreadPool *pool)
    : m_target(target), m_path(target.path), m_pool(pool ? pool : QThreadPool::globalInstance())
{
}

FolderCapabilities LocalFolderSource::capabilities() const
{
    // Real permission checks happen when an operation runs (no file operations yet).
    return FolderCapability::Create | FolderCapability::Rename | FolderCapability::Delete
           | FolderCapability::Write;
}

QFuture<FolderReadResult> LocalFolderSource::read()
{
    auto promise = std::make_shared<QPromise<FolderReadResult>>();
    QFuture<FolderReadResult> future = promise->future();
    promise->start();
    m_pool->start([promise, path = m_path, observer = m_observer]() {
        if (auto result = readDirectory(*promise, path, observer))
            promise->addResult(std::move(*result));
        promise->finish();
    });
    return future;
}

QFuture<FolderReadResult> LocalFolderSource::refresh()
{
    // A local folder has no cache: refreshing is reading again.
    return read();
}

bool LocalFolderSourceProvider::canOpen(const Target &target) const
{
    return target.kind() == TargetKind::Folder;
}

std::unique_ptr<FolderSource> LocalFolderSourceProvider::open(const Target &target) const
{
    const auto *folder = target.as<FolderTarget>();
    if (!folder)
        return nullptr;
    return std::make_unique<LocalFolderSource>(*folder);
}

} // namespace duo::core

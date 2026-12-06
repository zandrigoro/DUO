#include "duo/core/folders/local_folder_source.h"

#include "duo/core/platform/directory_lister.h"

#include <QFileInfo>
#include <QPromise>

#include <climits>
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
    const auto outcome = platform::listDirectory(
        path, items, LocalFolderSource::kBatchSize, [&](qsizetype entriesSoFar) {
            // Qt limits how often progress reaches watchers (a few times per second).
            promise.setProgressValue(static_cast<int>(qMin<qsizetype>(entriesSoFar, INT_MAX)));
            if (observer)
                observer(entriesSoFar);
            return promise.isCanceled();
        });
    switch (outcome) {
    case platform::ListOutcome::Done:
        break;
    case platform::ListOutcome::Stopped:
        return std::nullopt; // canceled
    case platform::ListOutcome::NotFound:
        return FolderReadResult::unavailable(UnavailableReason::NotFound);
    case platform::ListOutcome::AccessDenied:
        return FolderReadResult::unavailable(UnavailableReason::AccessDenied);
    case platform::ListOutcome::DeviceNotReady:
        return FolderReadResult::unavailable(UnavailableReason::DeviceNotReady);
    case platform::ListOutcome::IoError:
        return FolderReadResult::unavailable(UnavailableReason::IoError);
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

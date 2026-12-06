#pragma once

#include "duo/core/folders/folder_source.h"

#include <QThreadPool>

#include <functional>

namespace duo::core {

// A local directory (FolderTarget). Reads off the caller's thread on a QThreadPool and
// checks for cancellation every kBatchSize entries. Hidden entries are listed too
// (hiding them is the view's job).
class LocalFolderSource final : public FolderSource
{
public:
    static constexpr int kBatchSize = 256;

    // Called on the worker thread after every batch with the number of entries read so far
    // (also reported as the future's progress value).
    using BatchObserver = std::function<void(qsizetype entriesSoFar)>;

    // pool: where the reading runs; nullptr = QThreadPool::globalInstance().
    explicit LocalFolderSource(FolderTarget target, QThreadPool *pool = nullptr);

    const Target &target() const override { return m_target; }
    FolderCapabilities capabilities() const override;

    QFuture<FolderReadResult> read() override;
    QFuture<FolderReadResult> refresh() override;

    void setBatchObserver(BatchObserver observer) { m_observer = std::move(observer); }

private:
    Target m_target;
    QString m_path;
    QThreadPool *m_pool;
    BatchObserver m_observer;
};

// Opens LocalFolderSource for folder targets.
class LocalFolderSourceProvider final : public FolderSourceProvider
{
public:
    bool canOpen(const Target &target) const override;
    std::unique_ptr<FolderSource> open(const Target &target) const override;
};

} // namespace duo::core

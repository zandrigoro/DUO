#pragma once

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_types.h"

#include <QFileInfo>

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace duo::core::transfers_detail {

// What one task's worker thread and the queue (UI thread) share. Guarded by `mutex`.
struct TransferShared
{
    std::mutex mutex;
    std::condition_variable wake;

    // Queue -> worker.
    bool pauseRequested = false;
    bool cancelRequested = false;
    std::optional<ConflictAnswer> answer;

    // Worker -> queue.
    TransferState state = TransferState::Running;
    bool counting = true;
    bool countsObjects = false;
    qint64 totalFiles = 0;
    qint64 totalBytes = 0;
    qint64 doneFiles = 0;
    qint64 doneBytes = 0;
    qint64 copiedFiles = 0;
    QString currentFile;
    QList<TransferFailure> failures;
    std::optional<TransferConflict> conflict;
    std::optional<TransferProblem> problem;
    QStringList publishedNames;
    bool finished = false;
    bool dirty = false; // something changed since the queue last looked
};

// Runs one task on its own thread: counts, checks, then copies or moves item by item.
// Blocks (on the shared condition variable) while paused or waiting for a decision.
class TransferWorker
{
public:
    TransferWorker(std::shared_ptr<TransferShared> shared,
                   std::shared_ptr<platform::TransferFileSystem> fs, TransferKind kind,
                   QList<TransferItem> items);

    void run();

private:
    enum class Mode {
        Copy,
        CopyThenRemove, // a move across volumes: a source goes after its copy is published
        Rename,         // a move on one volume
    };
    enum class Resolution {
        Write,
        Replace,
        Merge,
        Skip,
        Cancelled,
    };
    struct Counts
    {
        qint64 files = 0;
        qint64 bytes = 0;
    };

    // Waits while paused. False when the task is cancelled.
    bool checkpoint();
    std::optional<ConflictAnswer> ask(const TransferConflict &conflict);
    // Counts the files inside `source` whose name is taken in `existing` (nested folders that
    // exist on both sides too). False when the answer or a cancel came first.
    bool countSameNames(const QString &source, const QString &existing, qint64 &count, int &steps);
    // An answer or a cancel arrived for the question on screen.
    bool answeredOrCancelled();
    Counts countTree(const QFileInfo &info);
    std::optional<TransferProblem> checkBeforeStart(const QList<Mode> &modes, qint64 neededBytes);

    void processItem(const QFileInfo &source, const QString &targetFolder, QString name, Mode mode,
                     int depth);
    void renameItem(const QFileInfo &source, const QString &targetFolder, const QString &name,
                    Resolution resolution, int depth);
    void copyFolder(const QFileInfo &source, const QString &targetFolder, const QString &name,
                    Mode mode, bool merge, int depth);
    void copyLink(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    void copyFile(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    // Decides what to do when `name` is taken in `targetFolder`; may change `name`.
    Resolution resolve(const QFileInfo &source, const QString &targetFolder, QString &name);

    void fail(const QFileInfo &source, const QString &targetFolder, TransferErrorKind kind,
              const QString &detail);
    void addDone(qint64 files, qint64 bytes);
    void addTotal(qint64 files, qint64 bytes);
    void published(const QString &name, int depth);
    void setCurrent(const QString &path);
    void removeQuietly(const QString &path);

    std::shared_ptr<TransferShared> m_shared;
    std::shared_ptr<platform::TransferFileSystem> m_fs;
    TransferKind m_kind;
    QList<TransferItem> m_items;
    bool m_cancelled = false;
    std::map<ConflictKind, ConflictAnswer> m_forAll;
    // Inside a folder merged with a rule for its same-name files: that rule (020-fix-7).
    std::optional<ConflictChoice> m_sameFiles;
    // The rule of the Merge that resolve() returned last, taken by the merge that follows.
    std::optional<ConflictChoice> m_mergeRule;
};

} // namespace duo::core::transfers_detail

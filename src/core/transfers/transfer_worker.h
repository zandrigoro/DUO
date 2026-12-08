#pragma once

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_types.h"

#include <QFileInfo>
#include <QHash>

#include <condition_variable>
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
    qint64 alreadyThere = 0;
    qint64 savedAsNumbered = 0;
    qint64 keptExisting = 0;
    qint64 leftInSource = 0;
    QString currentFile;
    QList<TransferFailure> failures;
    std::optional<TransferQuestion> question; // until answered (or the task ends)
    std::optional<TransferProblem> problem;
    QStringList publishedNames;
    bool finished = false;
    bool dirty = false; // something changed since the queue last looked
};

// Runs one task on its own thread (docs/design/transfer-conflicts.md): counts and classifies
// every object against the target, checks, publishes the one question if some file differs,
// then copies or moves everything else at once; the different files wait for the answer.
// Blocks (on the shared condition variable) while paused or waiting for the answer.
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
    // What an object is against the target (design section 1).
    enum class Kind {
        New,       // the name is free
        Same,      // a file with the same name, size and modification time
        Merge,     // a folder on a folder
        Clash,     // a file where a folder is, or the reverse
        Different, // a file with the same name and another size or time: asked about
    };
    struct Counts
    {
        qint64 files = 0;
        qint64 bytes = 0;
    };
    // The objects of one folder by nameKey(), so a name matches as the disk matches it.
    using Index = QHash<QString, QFileInfo>;
    // A different file waiting for the answer.
    struct Waiting
    {
        QFileInfo source;
        QString targetFolder;
        QFileInfo existing;
        Mode mode = Mode::Copy;
        int depth = 0;
    };
    // A source folder a move emptied (or should have): removed at the end, deepest first.
    struct Emptied
    {
        QString path;
        QString targetFolder;
        Mode mode = Mode::Copy;
    };

    // Waits while paused. False when the task is cancelled.
    bool checkpoint();
    Index indexOf(const QString &folder);
    std::optional<QFileInfo> find(const Index &index, const QString &folder, const QString &name) const;
    static Kind classify(const QFileInfo &source, const QFileInfo &existing);
    Counts countTree(const QFileInfo &info);
    // The counting pass for one object: totals, the bytes it needs, the question.
    void plan(const QFileInfo &source, const QString &targetFolder, const Index &index, Mode mode);
    std::optional<TransferProblem> checkBeforeStart(const QList<Mode> &modes, qint64 neededBytes);

    void processItem(const QFileInfo &source, const QString &targetFolder, const QString &name,
                     Mode mode, int depth, const Index &index);
    // Writes `source` under the free `name` in `targetFolder`.
    void write(const QFileInfo &source, const QString &targetFolder, const QString &name, Mode mode,
               int depth);
    void renameNew(const QFileInfo &source, const QString &targetFolder, const QString &name,
                   int depth);
    void mergeFolder(const QFileInfo &source, const QString &targetFolder, const QString &existing,
                     Mode mode, int depth);
    void sameFile(const QFileInfo &source, const QString &targetFolder, Mode mode);
    void copyFolder(const QFileInfo &source, const QString &targetFolder, const QString &name,
                    Mode mode, int depth);
    void copyLink(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    void copyFile(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    // The different files, once the answer is there.
    void settle();
    void settleOne(const Waiting &waiting, KeepVersions keep);
    std::optional<ConflictAnswer> waitForAnswer();
    void removeEmptiedFolders();

    void fail(const QFileInfo &source, const QString &targetFolder, TransferErrorKind kind,
              const QString &detail);
    void addDone(qint64 files, qint64 bytes);
    void addTotal(qint64 files, qint64 bytes);
    void bump(qint64 TransferShared::*counter);
    void published(const QString &name, int depth);
    void setCurrent(const QString &path);
    void removeQuietly(const QString &path);

    std::shared_ptr<TransferShared> m_shared;
    std::shared_ptr<platform::TransferFileSystem> m_fs;
    TransferKind m_kind;
    QList<TransferItem> m_items;
    bool m_cancelled = false;
    int m_steps = 0; // objects looked at since the last pause check
    Counts m_totals;
    qint64 m_neededBytes = 0;
    TransferQuestion m_question; // what the counting pass found
    QList<Waiting> m_waiting;
    QList<Emptied> m_emptied;
};

} // namespace duo::core::transfers_detail

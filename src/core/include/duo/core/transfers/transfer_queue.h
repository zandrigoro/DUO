#pragma once

#include "duo/core/targets/path_set.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_types.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <memory>
#include <vector>

namespace duo::core {

namespace transfers_detail {
struct TransferShared;
struct TransferTask;
} // namespace transfers_detail

// What F5 / F6 do with `count` objects of the folder `from` when the other pane shows `to`
// (empty: no folder there). The same folder: a copy goes next to the original, one object under
// a name the user is asked for; a move is refused (task 024).
enum class PaneTransfer {
    NoTarget,
    ToFolder,
    AskName,    // a copy of one object into its own folder
    CopyBeside, // of several: each gets its number without asking
    SameFolder, // a move: nothing to do
};
PaneTransfer paneTransfer(TransferKind kind, const QString &from, const QString &to, qsizetype count);

// The background transfer queue (task 020, inventory sections 5 and 12): one per app, shared
// by every window. A copy or a move becomes a task; tasks run one at a time in the order they
// were added, each on its own worker thread, so the window never waits. "One at a time" means
// one *running*: a task that waits for a decision or is paused lets the next one start.
// A task answered or resumed goes on at once. But two tasks whose folders overlap (the same
// target, one target inside the other, or one's source in or around the other's target)
// never run at the same time: the later one stays queued until the other ends (020-fix-7).
// A Delete never overtakes an earlier task with the same objects, nor is it overtaken (task 022);
// an undo or redo likewise, with the folders of its step (task 025).
//
// Before anything is written the task classifies every object against the target
// (docs/design/transfer-conflicts.md): new ones are written, the same file is left alone (a
// move removes its source), folders on folders are merged, a file meeting a folder is saved
// as "name (2)". Only files whose name is taken by a different file are asked about, in one
// question per task; a chosen folder with such a file inside waits as a whole, so nothing goes
// into it before the answer; everything else goes on meanwhile. Replaced files go to the
// Trash where the target disk has one (design section 8).
//
// Files are written safely: into "<name>.duo-<random>.tmp" in the target folder, the size
// checked, then renamed to the final name (Replace swaps it in only when it is complete).
// Pause and cancel act between data blocks; cancel removes the unfinished temporary file and
// keeps what was published. A move on one volume is a rename; a move across volumes copies
// and removes each source after its copy is published. Before the start the totals are
// counted and the free space is checked; a folder into itself is refused. One object's error
// does not stop the task: it is kept in failures().
//
// The window learns about changes through changed(), at most once per kNotifyMs (never once
// per file), and reads tasks().
class TransferQueue : public QObject
{
    Q_OBJECT

public:
    static constexpr int kNotifyMs = 100;
    static constexpr int kKeptFinished = 20;
    static constexpr int kTimeLeftAfterMs = 3000;

    // The local disks.
    explicit TransferQueue(QObject *parent = nullptr);
    // Another file system (tests: a fake volume boundary or free space).
    explicit TransferQueue(std::shared_ptr<platform::TransferFileSystem> fs,
                           QObject *parent = nullptr);
    // Cancels every task and waits for the workers (each stops at its next block).
    ~TransferQueue() override;

    // A new task: `sources` (files, folders, links) into `targetFolder`. Returns its id, or 0
    // when the same task (kind, sources, target) is not finished yet: it is not added twice.
    // `folders`: how many of the sources are folders, when the caller knows it, as a pane does: then
    // all of them are objects of one folder, and none is looked at here (task 028). The same for the
    // next two.
    quint64 add(TransferKind kind, const QStringList &sources, const QString &targetFolder,
                std::optional<qint64> folders = {});

    // A new task: copies `sources` (objects of one folder) next to themselves (task 024). `name`:
    // the name for a single source; empty: the first free number for each. Returns 0 as add() does.
    quint64 addCopyBeside(const QStringList &sources, const QString &name = {},
                          std::optional<qint64> folders = {});

    // A new task: deletes `sources` (files, folders, links of one folder), to the Trash or for
    // good (task 022). A disk without a Trash needs forGood = true, after the user said so:
    // otherwise its objects stay and fail with NoTrash. Returns 0 as add() does.
    quint64 addDelete(const QStringList &sources, bool forGood, std::optional<qint64> folders = {});

    // A new task: does the reverse of `step` (Undo), or of what its undo did (Redo). `forGood`: the
    // user agreed that copies on a disk without a Trash are deleted for good (task 025).
    quint64 addStep(const ActionStep &step, bool redo, bool forGood);

    // All tasks in list order: running and queued in their order, finished ones too (at most
    // kKeptFinished that failed and as many others; the oldest goes first).
    QList<TransferTaskInfo> tasks() const;
    std::optional<TransferTaskInfo> task(quint64 id) const;
    // Some task is queued, running, paused or waits for a decision.
    bool hasActiveTasks() const;
    int activeTaskCount() const;

    void pause(quint64 id);
    void resume(quint64 id);
    // Queued: cancelled at once. Running, paused, waiting: stops at the next block. Failed
    // (it did not start): removed from the list.
    void cancel(quint64 id);
    void cancelAll();
    // Cancels everything and waits until every worker has stopped (exit during transfers).
    void cancelAllAndWait();
    // A queued task goes before the queued task above it.
    void moveUp(quint64 id);
    // A finished task with failures runs again with only its failed objects.
    void retryFailed(quint64 id);
    // A task that did not start (Failed) is queued again.
    void retry(quint64 id);
    // Removes the finished tasks (done, cancelled, failed) from the list.
    void clearFinished();
    // Removes one finished task (done, cancelled, failed) from the list (the user hid the
    // list that showed it, so it was seen; 020-fix-7).
    // Nothing happens while it is active.
    void remove(quint64 id);
    // The answer to the task's question (design section 3). False (nothing changes) when no
    // question waits, a per-folder answer does not have one choice per folder, "Окремою
    // папкою" is given for files chosen directly, or the rows of the list are not one per
    // different file. Marked rows keep their own choice; the others follow the outcome.
    bool answer(quint64 id, const ConflictAnswer &answer);
    // The user agreed to TransferTaskInfo::trashQuestion; "no" is cancel(): nothing is deleted.
    // False when it does not wait.
    bool agreeToDelete(quint64 id);

    // changed() notifications so far (for tests and probes).
    int notificationCount() const { return m_notifications; }

signals:
    // Something in tasks() changed. At most once per kNotifyMs.
    void changed();
    // The worker of a task starts right after this (also when it is tried again).
    void taskStarting(quint64 id);
    // A task reached Done, Cancelled or Failed. Delivered with the notification that shows it.
    void taskFinished(quint64 id);

private:
    // The objects with their folders resolved, they themselves not: a link is copied, moved and
    // deleted itself, not its target.
    PathSet realObjects(const QStringList &sources, bool ofOneFolder);
    quint64 enqueue(std::unique_ptr<transfers_detail::TransferTask> task, QList<TransferItem> items,
                    std::optional<qint64> folders = {});
    void noteFinished(transfers_detail::TransferTask &task);
    // `task` is queued and may not start yet because of another one.
    bool isBlocked(const transfers_detail::TransferTask &task) const;
    void tick();
    void ensureTicking();
    void startNext();
    // `task` may not start while `other` is started and not finished: their folders overlap.
    static bool overlaps(const transfers_detail::TransferTask &task,
                         const transfers_detail::TransferTask &other);
    void start(transfers_detail::TransferTask &task);
    void join(transfers_detail::TransferTask &task);
    void trimFinished();
    transfers_detail::TransferTask *find(quint64 id);
    const transfers_detail::TransferTask *find(quint64 id) const;

    std::shared_ptr<platform::TransferFileSystem> m_fs;
    std::vector<std::unique_ptr<transfers_detail::TransferTask>> m_tasks;
    quint64 m_nextId = 1;
    QTimer m_timer;
    QElapsedTimer m_sinceNotify;
    bool m_dirty = false;
    bool m_waitingOutdated = false; // a task came, started or ended: waitsForFolders again
    QList<quint64> m_finishedToAnnounce;
    quint64 m_finishedCount = 0;
    int m_notifications = 0;
};

} // namespace duo::core

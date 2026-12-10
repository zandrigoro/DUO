#pragma once

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_times.h"
#include "duo/core/transfers/transfer_types.h"

#include <QFileInfo>
#include <QHash>
#include <QStringList>

#include <array>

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
    qint64 copiedFolders = 0;
    qint64 alreadyThere = 0;
    qint64 savedAsNumbered = 0;
    qint64 keptExisting = 0;
    qint64 leftInSource = 0;
    qint64 sameObject = 0;
    QString currentFile;
    std::optional<QString> downloadsFrom; // TransferTaskInfo::downloadsFrom
    QList<TransferFailure> failures;
    QList<TransferItem> toRetry; // when finished: the objects of the failures, each once
    std::optional<TransferQuestion> question; // until answered (or the task ends)
    std::optional<TrashQuestion> trashQuestion; // until the user agrees (the queue clears it)
    std::optional<TransferProblem> problem;
    QStringList publishedNames;
    qint64 totalObjects = 0;
    std::array<ResultGroupInfo, kResultGroupCount> groups{};
    QStringList separateFolders;
    QStringList numberedNames;
    qint64 folderCount = 0;
    qint64 fileCount = 0;
    bool finished = false;
    QList<DoneObject> journal; // when finished
    QList<DoneObject> left;
    bool dirty = false; // something changed since the queue last looked

    // Worker: waits while the task is paused. False when it is cancelled.
    bool checkpoint();
};

// The objects of `failures`, each once.
QList<TransferItem> itemsToRetry(const QList<TransferFailure> &failures);

// Where a file comes from when it has to be downloaded (task 029).
class Clouds
{
public:
    // TransferTaskInfo::downloadsFrom while `file` is copied.
    std::optional<QString> downloadsFrom(platform::TransferFileSystem &fs, const QFileInfo &file);

private:
    QHash<QString, QString> m_names; // by folder
};

// Runs one task on its own thread (docs/design/transfer-conflicts.md): counts and classifies
// every object against the target, checks, publishes the one question if some file differs,
// then copies or moves everything else at once. A chosen folder that merges into an existing
// one and has a different file inside waits as a whole, and so do the different files chosen
// directly; after the answer they go as it says (sections 2, 3). Every object ends in exactly
// one result group (section 7). Blocks (on the shared condition variable) while paused or
// waiting for the answer.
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
        Self,      // the same object reached by another path: nothing to do (020-fix-9)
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
        qint64 emptyFolders = 0; // folders with nothing inside (any depth counts its own)
        qint64 folders = 0;      // all folders, this one too
        qint64 needed = 0;       // the space the files take on the target disk
    };
    // The objects of the result (design section 7): files, and empty folders (or a folder a
    // move renames whole).
    struct Objects
    {
        qint64 files = 0;
        qint64 folders = 0;
        qint64 total() const { return files + folders; }
    };
    // The objects of one folder by nameKey(), so a name matches as the disk matches it.
    using Index = QHash<QString, QFileInfo>;
    // What the two volumes of an item allow (020-fix-9).
    struct Volumes
    {
        TimePrecision precision = TimePrecision::Fine; // the coarser of the two
        bool fat32Target = false;                      // no file of 4 GiB or more fits
        bool trash = false; // the target disk has a Trash: replaced files go there
        platform::NameRules names = platform::NameRules::Unix; // of the target disk
        qint64 cluster = 0; // the pieces in which the target disk gives out its space
    };
    // A different file waiting for the answer.
    struct Waiting
    {
        QFileInfo source;
        QString targetFolder;
        QFileInfo existing;
        Mode mode = Mode::Copy;
        int depth = 0;
        Volumes volumes;
        int folder = -1; // its ConflictFolder in the question; -1: none (asked late)
    };
    // What the answer keeps of one different file.
    struct Keep
    {
        KeepVersions versions;
        bool newerStays = false; // "Замінити лише старіші" kept the existing one: it is newer
        bool older = false;      // "Замінити лише старіші" replaces the existing one: it is older
    };
    // A source folder a move emptied (or should have): removed at the end, deepest first.
    struct Emptied
    {
        QString path;
        QString targetFolder;
        Mode mode = Mode::Copy;
        QString made;       // the folder made for it on the other disk; empty: it was there
        bool empty = false; // it had nothing inside: one object of the result
    };
    using ReplacedFile = std::shared_ptr<const DoneObject::Replaced>;

    // Waits while paused. False when the task is cancelled.
    bool checkpoint();
    Index indexOf(const QString &folder);
    std::optional<QFileInfo> find(const Index &index, const QString &folder, const QString &name) const;
    Kind classify(const QFileInfo &source, const QFileInfo &existing);
    // One object under the two paths (file identity, never path text).
    bool sameObject(const QString &a, const QString &b);
    Volumes volumesOf(const TransferItem &item);
    // One folder, whatever the paths (asked once for each pair).
    bool isSameFolder(const QString &a, const QString &b);
    Mode modeOf(const TransferItem &item);
    // What the card says of the disk and of one file's other name.
    void describeQuestion(TransferQuestion &question);
    // What a "same object" counts: one object for a rename, its files otherwise.
    Counts selfCounts(const QFileInfo &source, Mode mode);
    Counts countTree(const QFileInfo &info);
    Objects selfObjects(const QFileInfo &source, Mode mode);
    // What the task row says goes: `counts` of `source`, or itself when it is renamed whole.
    void addToRow(const QFileInfo &source, Mode mode, const Counts &counts);
    // The name "(2)" for `name`, noted for the result.
    QString numbered(const QString &folder, const QString &name, bool isFolder);
    // Files and empty folders under `info` (itself when it is a file or an empty folder).
    Objects objectsIn(const QFileInfo &info);
    // A pipe, socket or device (QFileInfo says neither file, folder nor link; the Platform
    // layer confirms): never opened.
    bool isSpecial(const QFileInfo &info);
    // The counting pass for one object: totals, the bytes it needs, the question. What it
    // finds about different, same and new files goes into `folder` and `files`.
    void plan(const QFileInfo &source, const QString &targetFolder, const Index &index, Mode mode,
              ConflictFolder &folder, QList<TransferConflict> &files);
    std::optional<TransferProblem> checkBeforeStart(qint64 neededBytes);
    bool isIntoItself(const TransferItem &item) const;

    void processItem(const QFileInfo &source, const QString &targetFolder, const QString &name,
                     Mode mode, int depth, const Index &index);
    // `source` cannot be written under its name: it fails, with everything in it.
    void refuseName(const QFileInfo &source, const QString &targetFolder, Mode mode);
    // Writes `source` under the free `name` in `targetFolder`.
    void write(const QFileInfo &source, const QString &targetFolder, const QString &name, Mode mode,
               int depth);
    void renameNew(const QFileInfo &source, const QString &targetFolder, const QString &name,
                   int depth);
    void mergeFolder(const QFileInfo &source, const QString &targetFolder, const QString &existing,
                     Mode mode, int depth);
    void sameFile(const QFileInfo &source, const QFileInfo &existing, const QString &targetFolder, Mode mode);
    void copyFolder(const QFileInfo &source, const QString &targetFolder, const QString &name,
                    Mode mode, int depth);
    void copyLink(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    void copyFile(const QFileInfo &source, const QString &targetFolder, const QString &name,
                  Mode mode, bool replace, int depth);
    // The different files and the folders that wait, once the answer is there.
    void settle();
    Keep keepFor(ConflictOutcome outcome, const QFileInfo &source, const QFileInfo &existing,
                 const Volumes &volumes) const;
    void settleOne(const Waiting &waiting, Keep keep);
    // "Окремою папкою": the whole item `index` goes in next to the existing folder.
    void writeSeparate(qsizetype index);
    std::optional<ConflictAnswer> waitForAnswer();
    void removeEmptiedFolders();

    // The journal for undo (task 025). `replaced`: the file that was at `target` before.
    void noteMoved(const QString &source, const QString &target, qint64 files, qint64 folders,
                   const ReplacedFile &replaced = {});
    void noteCopied(const QFileInfo &source, const QString &target, const ReplacedFile &replaced);
    // The existing file `target` goes to the Trash, where the disk has one; `replaced` describes
    // it. Otherwise the reason: it could not, and stays.
    std::optional<TransferErrorKind> putAway(const QString &target, QString *detail, ReplacedFile &replaced);

    // The name an item is written under when it is a copy next to the original.
    QString besideName(const TransferItem &item, const QFileInfo &source) const;

    void fail(const QFileInfo &source, const QString &targetFolder, TransferErrorKind kind,
              const QString &detail, const QString &leftOver = {});
    // The object `path` ended in `group` (design section 7).
    void record(ResultGroup group, const QString &path, qint64 files, qint64 folders);
    void recordFile(ResultGroup group, const QString &path) { record(group, path, 1, 0); }
    ResultGroup replacedGroup() const
    {
        if (m_replacesOlder)
            return m_volumes.trash ? ResultGroup::ReplacedOlderToTrash : ResultGroup::ReplacedOlderDeleted;
        return m_volumes.trash ? ResultGroup::ReplacedToTrash : ResultGroup::ReplacedDeleted;
    }
    // More (or fewer) objects than the counting saw: a rename became a copy.
    void addObjects(qint64 by);
    void addDone(qint64 files, qint64 bytes);
    void addTotal(qint64 files, qint64 bytes);
    void bump(qint64 TransferShared::*counter, qint64 by = 1);
    void published(const QString &name, int depth);
    void setCurrent(const QString &path, const std::optional<QString> &downloadsFrom = {});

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
    // Per item: its ConflictFolder (a merged folder that waits as a whole), or -1.
    QList<int> m_itemFolder;
    QList<Mode> m_modes;
    QList<Volumes> m_itemVolumes;
    QList<Counts> m_itemTotals;   // what the counting added to the totals for each item
    QList<Objects> m_itemObjects; // and to the objects
    int m_directFolder = -1;      // the ConflictFolder of the files chosen directly, or -1
    // Set while a waiting folder is written after the answer: different files inside are
    // settled at once, by this choice.
    std::optional<ConflictOutcome> m_decision;
    QHash<QString, KeepVersions> m_rows; // the list's choice per different file (by source)
    ResultGroup m_writeGroup = ResultGroup::Done; // where a written object is counted
    bool m_replacesOlder = false; // the file being replaced is, by "Замінити лише старіші"
    qint64 m_rowFolders = 0;
    qint64 m_rowFiles = 0;
    QStringList m_pending; // waiting folders and files not settled yet (for "Скасовано")
    Objects m_objects;     // the objects counted
    QList<bool> m_intoItself; // by item: it holds its target folder, so it is left out
    qint64 m_emptyThere = 0; // empty folders that are in the target already
    QHash<QString, TransferItem> m_besideItems; // by source: a retry needs the name too
    bool m_vanished = false; // a source went away after the counting: totals may differ
    QList<Emptied> m_emptied;
    QList<DoneObject> m_journal;
    Volumes m_volumes;                  // of the item being counted or written
    // By folder, source and target: 100,000 files of one folder ask once (task 028).
    QHash<std::pair<QString, QString>, Volumes> m_folderVolumes;
    QHash<std::pair<QString, QString>, bool> m_sameFolders;
    QHash<QString, QString> m_volumeIds;
    Clouds m_clouds;
};

} // namespace duo::core::transfers_detail

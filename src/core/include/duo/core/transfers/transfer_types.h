#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/action_step.h"

#include <array>
#include <optional>
#include <utility>

namespace duo::core {

enum class TransferKind {
    Copy,
    Move,
    Delete, // to the Trash, or for good (task 022)
    Undo,   // takes back a step of the history (task 025)
    Redo,   // does an undone step again
};

// The state of a transfer task (task 020, inventory section 12).
enum class TransferState {
    Queued,         // waits for its turn
    Running,        // counting or copying
    Paused,         // stopped at a block boundary by the user
    DecisionNeeded, // only the different files are left; they wait for question()'s answer
    Failed,         // did not start: problem() says why; nothing was written
    Done,           // finished; failures() lists what could not be done
    Cancelled,      // stopped by the user; what was published stays
};

// A task that still has work to do or waits for the user.
bool isActiveTransferState(TransferState state);
bool isFinishedTransferState(TransferState state);

// One source object and the folder it goes into, under its own name.
struct TransferItem
{
    QString source;
    QString targetFolder;
    // A copy next to the original (task 024, F5 with the same folder in both panes): always
    // something new, never merged or compared, under `name`; empty, or taken meanwhile: the
    // first free number (copyName).
    bool beside = false;
    QString name = {};

    bool operator==(const TransferItem &) const = default;
};

// Why one object could not be copied or moved. The app words it; `detail` is the system's
// text.
enum class TransferErrorKind {
    SourceMissing,      // the source is gone
    CannotRead,         // the source could not be read (no access, in use, disk error)
    CannotWrite,        // the target could not be written (no access, disk full)
    CannotCreateFolder, // the target folder could not be created
    CannotCreateLink,   // the symbolic link could not be created
    CannotReplace,      // the existing object could not be replaced (read-only, in use)
    CannotPublish,      // the finished temporary file could not get its name
    SizeChanged,        // the copy's size is not the source's (the source changed meanwhile)
    CannotRemoveSource, // a move across volumes: the copy is there, the source stays
    // A move on one volume: everything inside the folder moved, but the emptied source folder
    // could not be removed (nothing was copied).
    CannotRemoveMovedFolder,
    // A move: the same file was in the target already, but the source could not be removed.
    CannotRemoveMovedFile,
    // The existing file could not be moved to the Trash, so it stayed and the new one was
    // not written (020-fix-12).
    CannotMoveToTrash,
    // The file is 4 GiB or more and the target is FAT32: refused before writing (020-fix-9).
    TooLargeForFat32,
    // The target disk does not take the name (task 028): a character, a device name, a dot or a
    // space at the end, too long. Or, on Windows, the source cannot be reached by such a name.
    NameNotAllowed,
    // Windows would delete it for good instead: an existing file that should be replaced, or a
    // copy that is undone (TransferFileSystem::trashLimit). It stays.
    TooLargeForTrash,
    // The same, because its path (or one inside the folder) is too long for the Recycle Bin.
    PathTooLongForTrash,
    // Delete (task 022).
    CannotTrash,  // it could not be moved to the Trash; it stays where it is
    CannotDelete, // it could not be deleted for good
    NoTrash,      // the disk has no Trash (any more): never deleted for good without asking
    // Undo and redo (task 025). The object stays as it is.
    ChangedSince,       // it is not what the action left
    PlaceTaken,         // something else is where it was (TransferFailure::stuck)
    PlaceMissing,       // the folder it was in is gone
    DiskGone,           // the disk is not connected
    NotInTrash,         // it is no longer in the Trash
    FolderNotEmpty,     // the created folder has something in it
    ReplacedForGood,    // the file it replaced was deleted for good
    ReplacedNotInTrash, // the file it replaced is no longer in the Trash
    CannotMoveBack,     // the system refused
    CannotRestore,      // the system refused to take it out of the Trash
};

struct TransferFailure
{
    TransferItem item;
    TransferErrorKind kind = TransferErrorKind::CannotRead;
    QString detail;
    platform::SystemErrorCause cause = platform::SystemErrorCause::Other; // what `detail` means
    // Delete: the object inside the folder `item` that stood in the way; empty: the item itself.
    QString stuck = {};
    // An unfinished copy that could not be removed (the disk went away): its path (task 028).
    QString leftOver = {};

    const QString &object() const { return stuck.isEmpty() ? item.source : stuck; }
};

// Trying this object again can help (no access, in use, disk full, a read error); a source
// that is gone, a file too large for FAT32 or the Trash, or a bad name stays as it is (task 021).
bool isRetryableFailure(const TransferFailure &failure);

// One side of a conflict, as the card shows it.
struct ConflictSide
{
    qint64 size = 0;
    QDateTime modifiedUtc;
};

// A file whose name is taken in the target by a file with another size or time (design
// docs/design/transfer-conflicts.md, section 1): the only kind of conflict DUO asks about.
struct TransferConflict
{
    QString source;     // the incoming file
    QString targetPath; // the existing file
    ConflictSide incoming;
    ConflictSide existing;
};

// One place with different files (design sections 2, 3): a chosen folder that merges into an
// existing one and has at least one different file inside (any depth), which waits as a whole
// until the answer; or the files chosen directly into the target folder (3.3).
struct ConflictFolder
{
    QString source;       // the incoming folder; empty: files directly in the target folder
    QString targetPath;   // the existing folder, or the target folder
    QString separateName; // "9.12.2026 (2)": where "Окремою папкою" puts it (merged only)
    qsizetype firstFile = 0; // its different files: TransferQuestion::files[firstFile, +fileCount)
    qsizetype fileCount = 0;
    qint64 sameFiles = 0;     // same name, size and time
    qint64 newFiles = 0;      // nothing with that name in the target (files, empty folders)
    qint64 existingFiles = 0; // files in the existing folder now (any depth)
    qint64 incomingFiles = 0; // files in the incoming folder (any depth)
    // Different files whose existing version is newer (or as new): "Замінити лише старіші"
    // keeps them (3.2).
    qint64 existingNewer = 0;
    QStringList newPaths; // the new ones, for the plain list behind their count (3.6)

    bool merged() const { return !source.isEmpty(); }
};

// The one question of a task (design section 3): every different file it found, by folder,
// and what it does without asking.
struct TransferQuestion
{
    QList<TransferConflict> files; // every different file, folder by folder
    QList<ConflictFolder> folders; // at least one; each owns a range of `files`
    qint64 sameFiles = 0;     // same name, size and time: left alone
    qint64 mergedFolders = 0; // folders that exist on both sides: merged
    // The target disk has a Trash: replaced files go there; otherwise they are deleted for
    // good, and the card says so beforehand (3.7, section 8).
    bool trash = true;
    bool removable = false; // the target disk is a removable one (the card says "на флешці")
    QString numberedName;   // exactly one file: the name "Зберегти обидва" gives it
    // Nothing differs: the whole copy is there already (task 024). `files` is empty, `folders`
    // are the chosen folders; only Separate and Existing (skip) make sense.
    bool identical = false;

    bool asks() const { return identical || !files.isEmpty(); }
};

// What to do with the different files (design section 3).
enum class ConflictOutcome {
    Incoming, // "Замінити": the incoming versions replace the existing ones
    Existing, // "Пропустити": the existing versions stay; a move leaves the incoming ones
    Newer,    // "Замінити лише старіші": per file, the later modification time stays
    Both,     // "Зберегти обидва": the incoming one is saved as "name (2).ext"
    Separate, // "Окремою папкою": the whole incoming folder goes in as "name (2)" (merged only)
    PerFile,  // the list (section 4): ConflictAnswer::perFile
};

// One row of the list: which versions stay. Only incoming: replace; only existing: skip; both:
// keep both. None: the row is not marked and follows the outcome of its folder (task 021);
// with the outcome PerFile the existing one stays.
struct KeepVersions
{
    bool incoming = false;
    bool existing = false;

    bool marked() const { return incoming || existing; }
    bool operator==(const KeepVersions &) const = default;
};

struct ConflictAnswer
{
    ConflictOutcome outcome = ConflictOutcome::Existing; // for every folder, unless perFolder
    QList<ConflictOutcome> perFolder; // empty, or one per TransferQuestion::folders (3.4)
    // Empty, or one per TransferQuestion::files, in that order: the rows marked in the list.
    // They win over the outcome, except over Separate, which takes the folder as a whole.
    QList<KeepVersions> perFile;

    ConflictOutcome outcomeOf(qsizetype folder) const
    {
        return perFolder.isEmpty() ? outcome : perFolder.value(folder, outcome);
    }
    // `rows`: the rows marked in the list; the others follow `outcome`.
    static ConflictAnswer all(ConflictOutcome outcome, QList<KeepVersions> rows = {})
    {
        ConflictAnswer answer;
        answer.outcome = outcome;
        answer.perFile = std::move(rows);
        return answer;
    }
    static ConflictAnswer each(QList<KeepVersions> rows)
    {
        ConflictAnswer answer;
        answer.outcome = ConflictOutcome::PerFile;
        answer.perFile = std::move(rows);
        return answer;
    }
    // A choice per folder, and the marked rows.
    static ConflictAnswer folders(QList<ConflictOutcome> outcomes, QList<KeepVersions> rows = {})
    {
        ConflictAnswer answer;
        answer.outcome = ConflictOutcome::Existing;
        answer.perFolder = std::move(outcomes);
        answer.perFile = std::move(rows);
        return answer;
    }
};

// Where each object the user chose ended (design section 7, "Подробиці"). An object is a file
// (also a link or a pipe) or an empty folder; a folder renamed whole by a move on one disk is
// one object. Every object is in exactly one group.
enum class ResultGroup {
    Done,            // copied or moved
    SameRemoved,     // a move: the same file was there already, so only the source went
    ReplacedToTrash, // the new version replaced the old one, which is in the Trash
    ReplacedDeleted, // the new version replaced the old one, which is deleted (no Trash)
    ReplacedOlderToTrash, // the same two, by "Замінити лише старіші"
    ReplacedOlderDeleted,
    Numbered,        // saved as "name (2)": "Зберегти обидва", or the name was taken by a folder
    Separate,        // "Окремою папкою": in the new folder "name (2)"
    KeptExisting,    // the user skipped it: the existing one stays (a move: this one too)
    ExistingNewer,   // "Замінити лише старіші", and the existing one was newer
    AlreadyThere,    // a copy: the same file (or the empty folder) was there already
    SamePlace,       // the source and the target are one object
    NotRegular,      // a pipe, socket or device: never opened
    IntoItself,      // a folder that holds the target folder; the other items are done (024-fix-2)
    Cancelled,       // not done: the task was cancelled
    Failed,          // TransferTaskInfo::failures says why
    DeletedForGood,  // a Delete to the Trash: too large for it, and the user agreed (task 028)
};
inline constexpr int kResultGroupCount = int(ResultGroup::DeletedForGood) + 1;

// The object is in the target now (or deleted): what the result line counts.
constexpr bool isDoneGroup(ResultGroup group)
{
    return group <= ResultGroup::Separate || group == ResultGroup::DeletedForGood;
}

struct ResultGroupInfo
{
    qint64 files = 0;
    qint64 folders = 0;
    QStringList paths; // the objects (a folder stands for what it holds); when finished

    qint64 objects() const { return files + folders; }
};

// The question of a Delete to the Trash, before anything is deleted: these of the chosen objects
// do not fit in the Trash, or have too long a path for it, and can only be deleted for good (task
// 028). The rest goes to the Trash.
struct TrashQuestion
{
    QStringList paths;
    qint64 files = 0;
    qint64 folders = 0;
    bool tooLarge = false; // some of them
    bool tooLong = false;  // some of them
};

// Why a task did not start.
struct TransferProblem
{
    enum class Kind {
        NotEnoughSpace, // neededBytes > availableBytes on the target volume
        IntoItself,     // only folders into themselves or into their subfolders (path: the first)
        TargetMissing,  // the target folder is gone (path)
    };
    Kind kind = Kind::NotEnoughSpace;
    qint64 neededBytes = 0;
    qint64 availableBytes = 0;
    QString path;
};

// What the window shows of one task.
struct TransferTaskInfo
{
    quint64 id = 0;
    quint64 finishedOrder = 0; // 0: not finished; the task that finished last has the largest
    TransferKind kind = TransferKind::Copy;
    TransferState state = TransferState::Queued;
    QString targetFolder; // where the task was sent; Delete: the folder the objects are in
    bool forGood = false; // Delete: not to the Trash
    QList<TransferItem> items;
    // What goes: the folders chosen and the folders inside them, and all the files. Before the
    // counting ends only what was chosen; a folder a move renames whole is not looked into.
    qint64 folderCount = 0;
    qint64 fileCount = 0;
    // False: very many objects that nobody has looked at yet; fileCount is all of them (task 029).
    bool kindsKnown = true;
    // Queued, because a started task works in the same folders.
    bool waitsForFolders = false;

    bool counting = true; // totals are not known yet
    // The totals count objects at the top of the move (a move on one volume renames whole
    // folders), not the files inside them.
    bool countsObjects = false;
    qint64 totalFiles = 0;
    qint64 totalBytes = 0;
    qint64 doneFiles = 0;   // handled: copied, skipped or failed
    qint64 doneBytes = 0;
    qint64 copiedFiles = 0; // published in the target (a move: moved)
    // Folders made in the target (a copy, a move across volumes), or whole folders renamed
    // (a move on one volume). A folder merged into an existing one is not counted (020-fix-11).
    qint64 copiedFolders = 0;
    // The result line (design section 7).
    qint64 alreadyThere = 0;   // a copy: the same file was there already
    qint64 savedAsNumbered = 0; // saved as "name (2)": a type clash, or "Both"
    qint64 keptExisting = 0;   // a copy: the existing version stayed ("Наявні")
    qint64 leftInSource = 0;   // a move: stayed in the source because the existing one stayed
    qint64 sameObject = 0;     // the source and the target are one object (another path to
                               // it): nothing was done (020-fix-9)
    double bytesPerSecond = 0;           // smoothed
    std::optional<qint64> secondsLeft;   // after kTimeLeftAfterMs of running
    QString currentFile;                 // the source being copied
    // currentFile is only in the cloud, so copying it downloads it: from where ("OneDrive"; an
    // empty name: unknown). Nothing: it is on this computer (task 029).
    std::optional<QString> downloadsFrom;

    QList<TransferFailure> failures;
    // The one question, from the end of the counting until it is answered: the task goes on
    // with everything else meanwhile (design section 2).
    std::optional<TransferQuestion> question;
    std::optional<TrashQuestion> trashQuestion; // Delete, state DecisionNeeded; nothing is done yet
    std::optional<TransferProblem> problem;   // state Failed
    QStringList publishedNames; // names published directly in targetFolder

    // The result (design section 7): the objects chosen, and where each one ended.
    qint64 totalObjects = 0;
    std::array<ResultGroupInfo, kResultGroupCount> groups{};
    // The folders written in as "name (2)" by "Окремою папкою" (their names).
    QStringList separateFolders;
    QStringList numberedNames; // the names the objects of ResultGroup::Numbered got
    // What was done on the disk, in order, for the history (task 025); when finished. Nothing
    // for what was deleted for good. (The groups of a Delete hold the chosen objects, never what
    // is inside a folder.)
    QList<DoneObject> journal;
    ActionStep step;        // Undo, Redo: the step
    QList<DoneObject> left; // Undo, Redo: what of it can be tried another time

    const ResultGroupInfo &group(ResultGroup which) const { return groups[size_t(which)]; }
    bool takesStep() const { return kind == TransferKind::Undo || kind == TransferKind::Redo; }
    // Copied or moved, replaced, or saved as "(2)": what the line counts as done.
    qint64 doneObjects() const
    {
        qint64 done = 0;
        for (int g = 0; g < kResultGroupCount; ++g)
            done += isDoneGroup(static_cast<ResultGroup>(g)) ? groups[size_t(g)].objects() : 0;
        return done;
    }
    // Finished with a real failure: it did not start, or some object could not be done. What the
    // user chose (skipped, cancelled) and what was already there is none.
    bool hasFailed() const;
    // "Повторити" is offered: the task did not start for lack of space, or some object failed
    // in a way another try can fix. Never for "into itself" or a target folder that is gone,
    // nor for an undo: the history keeps what can be tried again.
    bool canRetry() const;
};

} // namespace duo::core

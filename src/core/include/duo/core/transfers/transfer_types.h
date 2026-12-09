#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <utility>

namespace duo::core {

enum class TransferKind {
    Copy,
    Move,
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
};

struct TransferFailure
{
    TransferItem item;
    TransferErrorKind kind = TransferErrorKind::CannotRead;
    QString detail;
};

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
    // Different files whose existing version is newer (or as new): "Оновити до новіших"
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
};

// What to do with the different files (design section 3).
enum class ConflictOutcome {
    Incoming, // "Замінити" / "Новий": the incoming versions replace the existing ones
    Existing, // "Залишити наявні": the existing versions stay; a move leaves the incoming ones
    Newer,    // "Оновити до новіших": per file, the later modification time stays
    Both,     // "Зберегти обидві": the incoming one is saved as "name (2).ext"
    Separate, // "Окремою папкою": the whole incoming folder goes in as "name (2)" (merged only)
    PerFile,  // the list (section 4): ConflictAnswer::perFile
};

// One row of the list: which versions stay. Both: keep both; none: the existing one stays.
struct KeepVersions
{
    bool incoming = false;
    bool existing = false;
};

struct ConflictAnswer
{
    ConflictOutcome outcome = ConflictOutcome::Existing; // for every folder, unless perFolder
    QList<ConflictOutcome> perFolder; // empty, or one per TransferQuestion::folders (3.4)
    QList<KeepVersions> perFile;      // PerFile: one per TransferQuestion::files, in that order

    ConflictOutcome outcomeOf(qsizetype folder) const
    {
        return perFolder.isEmpty() ? outcome : perFolder.value(folder, outcome);
    }
    static ConflictAnswer all(ConflictOutcome outcome)
    {
        ConflictAnswer answer;
        answer.outcome = outcome;
        return answer;
    }
    static ConflictAnswer each(QList<KeepVersions> rows)
    {
        ConflictAnswer answer;
        answer.outcome = ConflictOutcome::PerFile;
        answer.perFile = std::move(rows);
        return answer;
    }
    // A choice per folder; `rows` (one per file) is read for the folders answered PerFile.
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
    Done,            // copied or moved (a move: also the same file that was there already)
    ReplacedToTrash, // the new version replaced the old one, which is in the Trash
    ReplacedDeleted, // the new version replaced the old one, which is deleted (no Trash)
    Numbered,        // saved as "name (2)": "Зберегти обидві", or the name was taken by a folder
    AlreadyThere,    // a copy: the same file (or the empty folder) was there already
    SamePlace,       // the source and the target are one object
    KeptExisting,    // the user kept the existing one (a move: this one stays in the source)
    ExistingNewer,   // "Оновити до новіших", and the existing one was newer
    NotRegular,      // a pipe, socket or device: never opened
    Cancelled,       // not done: the task was cancelled
    Failed,          // TransferTaskInfo::failures says why
};
inline constexpr int kResultGroupCount = int(ResultGroup::Failed) + 1;

struct ResultGroupInfo
{
    qint64 files = 0;
    qint64 folders = 0;
    QStringList paths; // the objects (a folder stands for what it holds); when finished

    qint64 objects() const { return files + folders; }
};

// Why a task did not start.
struct TransferProblem
{
    enum class Kind {
        NotEnoughSpace, // neededBytes > availableBytes on the target volume
        IntoItself,     // a folder into itself or into one of its subfolders (path)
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
    TransferKind kind = TransferKind::Copy;
    TransferState state = TransferState::Queued;
    QString targetFolder; // where the task was sent
    QList<TransferItem> items;
    bool singleFolder = false; // the task has one item, and it is a folder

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

    QList<TransferFailure> failures;
    // The one question, from the end of the counting until it is answered: the task goes on
    // with everything else meanwhile (design section 2).
    std::optional<TransferQuestion> question;
    std::optional<TransferProblem> problem;   // state Failed
    QStringList publishedNames; // names published directly in targetFolder

    // The result (design section 7): the objects chosen, and where each one ended.
    qint64 totalObjects = 0;
    std::array<ResultGroupInfo, kResultGroupCount> groups{};
    // The folders written in as "name (2)" by "Окремою папкою" (their names).
    QStringList separateFolders;

    const ResultGroupInfo &group(ResultGroup which) const { return groups[size_t(which)]; }
    // Copied or moved, replaced, or saved as "(2)": what the line counts as done.
    qint64 doneObjects() const
    {
        return group(ResultGroup::Done).objects() + group(ResultGroup::ReplacedToTrash).objects()
               + group(ResultGroup::ReplacedDeleted).objects()
               + group(ResultGroup::Numbered).objects();
    }
};

} // namespace duo::core

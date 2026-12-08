#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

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
    DecisionNeeded, // waits for the answer to a conflict (conflict())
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
};

struct TransferFailure
{
    TransferItem item;
    TransferErrorKind kind = TransferErrorKind::CannotRead;
    QString detail;
};

// What meets what when a name is taken in the target folder.
enum class ConflictKind {
    FileOnFile,
    FolderOnFolder,
    FileAndFolder, // a file and a folder: they never replace each other
};

// One side of a conflict, as the row shows it.
struct ConflictSide
{
    bool isFolder = false;
    std::optional<qint64> size; // files only
    QDateTime modifiedUtc;
};

struct TransferConflict
{
    QString source;     // the object being copied or moved
    QString targetPath; // the object already in the target folder
    ConflictKind kind = ConflictKind::FileOnFile;
    ConflictSide incoming;
    ConflictSide existing;
    // FolderOnFolder: how many files and links inside the new folder (nested folders too)
    // already have their name in the existing folder (names only). Empty while counting.
    std::optional<qint64> sameNameFiles;
};

enum class ConflictChoice {
    Skip,
    Replace,        // files only; written to a temporary file first, then swapped
    ReplaceIfNewer, // files only; else skipped
    KeepBoth,       // the new one gets " (2)", " (3)"... before the extension
    OtherName,      // the new one gets the name the user typed
    Merge,          // folder onto folder: the content goes on with its own conflicts
};

// The choices the row offers for a conflict of this kind.
QList<ConflictChoice> allowedConflictChoices(ConflictKind kind);
bool isConflictChoiceAllowed(ConflictKind kind, ConflictChoice choice);

struct ConflictAnswer
{
    ConflictChoice choice = ConflictChoice::Skip;
    QString otherName; // ConflictChoice::OtherName
    // "For all in this task": the same choice for the next conflicts of the same kind
    // (not for OtherName).
    bool forAll = false;
    // Merge only: what happens to every file inside whose name is taken (Skip, Replace,
    // ReplaceIfNewer or KeepBoth), nested folders merged the same way, without asking
    // (020-fix-7). Empty: each conflict inside is asked about. A file meeting a folder is
    // always asked about.
    std::optional<ConflictChoice> sameFiles;
};

// The choices a Merge may apply to the same-name files inside.
bool isSameFilesRuleAllowed(ConflictChoice choice);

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
    qint64 copiedFiles = 0; // published in the target
    double bytesPerSecond = 0;           // smoothed
    std::optional<qint64> secondsLeft;   // after kTimeLeftAfterMs of running
    QString currentFile;                 // the source being copied

    QList<TransferFailure> failures;
    std::optional<TransferConflict> conflict; // state DecisionNeeded
    std::optional<TransferProblem> problem;   // state Failed
    QStringList publishedNames; // names published directly in targetFolder
};

} // namespace duo::core

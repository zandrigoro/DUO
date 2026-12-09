#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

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

// The one question of a task (design section 3): every different file it found, and what it
// does without asking, for the card's grey line.
struct TransferQuestion
{
    QList<TransferConflict> files;
    qint64 sameFiles = 0;     // same name, size and time: left alone
    qint64 mergedFolders = 0; // folders that exist on both sides: merged
};

// Which version stays (design section 3).
enum class ConflictOutcome {
    Incoming, // "Нові": the incoming versions replace the existing ones
    Existing, // "Наявні": the existing versions stay; on a move the incoming ones stay in the source
    Newer,    // "Новіші з двох": per file, the later modification time stays
    Both,     // "Обидві": the incoming one is saved as "name (2).ext"
    PerFile,  // "Вирішити для кожного…": ConflictAnswer::perFile
};

// One row of "Вирішити для кожного…": which versions stay. Both: keep both; none: the
// existing one stays.
struct KeepVersions
{
    bool incoming = false;
    bool existing = false;
};

struct ConflictAnswer
{
    ConflictOutcome outcome = ConflictOutcome::Existing;
    QList<KeepVersions> perFile; // PerFile: one per TransferQuestion::files, in that order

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
};

} // namespace duo::core

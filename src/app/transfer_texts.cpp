#include "transfer_texts.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QLocale>

#include <algorithm>

#include "duo/core/transfers/transfer_names.h"
#include "transfer_attention.h"

namespace duo::app {

using core::ConflictOutcome;
using core::ResultGroup;
using core::TransferState;

namespace {

bool isCopy(const core::TransferTaskInfo &task)
{
    return task.kind == core::TransferKind::Copy;
}

bool isDelete(const core::TransferTaskInfo &task)
{
    return task.kind == core::TransferKind::Delete;
}

QString sourceFolder(const core::TransferTaskInfo &task)
{
    return task.items.isEmpty() ? QString() : QFileInfo(task.items.first().source).absolutePath();
}

QString dot()
{
    return QStringLiteral(" · ");
}

// The one chosen object.
QString itemName(const core::TransferTaskInfo &task)
{
    return task.items.isEmpty() ? QString() : core::folderName(task.items.first().source);
}

// The one object of `group`: a file inside the chosen folder is named itself.
QString nameIn(const core::TransferTaskInfo &task, ResultGroup group)
{
    const QStringList &paths = task.group(group).paths;
    return paths.size() == 1 ? core::folderName(paths.first()) : itemName(task);
}

// One object was chosen, and it is one object.
bool isOne(const core::TransferTaskInfo &task)
{
    return task.items.size() == 1 && task.totalObjects == 1;
}

// The groups that hold something.
QList<ResultGroup> groupsOf(const core::TransferTaskInfo &task)
{
    QList<ResultGroup> groups;
    for (int g = 0; g < core::kResultGroupCount; ++g) {
        if (task.groups[size_t(g)].objects() > 0)
            groups << static_cast<ResultGroup>(g);
    }
    return groups;
}

} // namespace

QString TransferTexts::quoted(const QString &name)
{
    return tr("“%1”", "a name in quotation marks").arg(name);
}

TransferTexts::Line TransferTexts::Line::of(const QString &sentence)
{
    const qsizetype colon = sentence.indexOf(QLatin1String(": "));
    const qsizetype name = sentence.indexOf(quoted(QString()).left(1));
    const qsizetype middle = sentence.indexOf(dot());
    if (colon < 0 || (name >= 0 && name < colon) || (middle >= 0 && middle < colon))
        return {{}, sentence};
    return {sentence.left(colon + 1), sentence.mid(colon + 1)};
}

QString TransferTexts::size(qint64 bytes)
{
    if (bytes < 1024)
        return tr("%1 B").arg(bytes);
    return QLocale::system().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString TransferTexts::dateTime(const QDateTime &utc)
{
    if (!utc.isValid())
        return {};
    const QLocale locale = QLocale::system();
    QString format = locale.dateFormat(QLocale::ShortFormat);
    if (!format.contains(QLatin1String("yyyy")))
        format.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    const QDateTime local = utc.toLocalTime();
    return locale.toString(local.date(), format) + QLatin1Char(' ')
           + locale.toString(local.time(), QLocale::ShortFormat);
}

QString TransferTexts::speed(double bytesPerSecond)
{
    return tr("%1/s").arg(size(static_cast<qint64>(bytesPerSecond)));
}

QString TransferTexts::duration(qint64 seconds)
{
    if (seconds < 60)
        return tr("~%1 s left").arg(std::max<qint64>(seconds, 1));
    if (seconds < 3570)
        return tr("~%1 min left").arg((seconds + 30) / 60);
    return tr("~%1 h left").arg((seconds + 1800) / 3600);
}

int TransferTexts::percent(const core::TransferTaskInfo &task)
{
    if (task.counting)
        return -1;
    if (task.totalBytes > 0)
        return static_cast<int>(std::min<qint64>(100, task.doneBytes * 100 / task.totalBytes));
    if (task.totalFiles > 0)
        return static_cast<int>(std::min<qint64>(100, task.doneFiles * 100 / task.totalFiles));
    return 100;
}

// ---------------------------------------------------------------- the task row

QString TransferTexts::objects(const core::TransferTaskInfo &task)
{
    const QString folders = tr("%n folder(s)", "what is copied", static_cast<int>(task.folderCount));
    const QString files = tr("%n file(s)", "what is copied", static_cast<int>(task.fileCount));
    if (task.folderCount > 0 && task.fileCount > 0)
        return folders + QStringLiteral(", ") + files;
    return task.folderCount > 0 ? folders : files;
}

QString TransferTexts::objectCount(qint64 folders, qint64 files)
{
    const QString d = tr("%n folder(s)", "how many", static_cast<int>(folders));
    const QString f = tr("%n file(s)", "how many", static_cast<int>(files));
    if (folders > 0 && files > 0)
        return d + QStringLiteral(", ") + f;
    return folders > 0 ? d : f;
}

QString TransferTexts::withRoute(const core::TransferTaskInfo &task, const QString &what)
{
    const auto [from, to] = core::shortFolderNames(sourceFolder(task), task.targetFolder);
    return tr("%1 from “%2” to “%3”").arg(what, from, to);
}

QStringList TransferTexts::placeNames(const core::TransferTaskInfo &task)
{
    if (task.takesStep()) {
        QStringList names;
        for (const QString &name : {task.step.name, task.step.newName}) {
            if (!name.isEmpty())
                names << quoted(name);
        }
        return names;
    }
    if (isDelete(task))
        return {quoted(core::folderName(task.targetFolder))};
    const auto [from, to] = core::shortFolderNames(sourceFolder(task), task.targetFolder);
    return {quoted(from), quoted(to)};
}

QString TransferTexts::places(const core::TransferTaskInfo &task)
{
    if (task.takesStep())
        return stepName(task.step); // what matters is the action
    if (isDelete(task))
        return (task.forGood ? tr("from “%1” for good") : tr("from “%1” to the Trash"))
            .arg(core::folderName(task.targetFolder));
    const auto [from, to] = core::shortFolderNames(sourceFolder(task), task.targetFolder);
    const QString text = tr("from “%1” to “%2”").arg(from, to);
    // A disk without a Trash is named while the card waits: replacing there is for good.
    const QString drive = core::driveName(task.targetFolder);
    if (task.question && !task.question->trash && !drive.isEmpty())
        return tr("%1 on %2", "from … to a folder, on the drive E:").arg(text, drive);
    return text;
}

QString TransferTexts::ofAll(const core::TransferTaskInfo &task)
{
    // Only folders into themselves were left out: "8 of 9" of what was chosen, not of the files
    // inside the others and those folders together.
    const qint64 left = task.group(ResultGroup::IntoItself).objects();
    if (left > 0 && left < task.items.size() && task.doneObjects() + left == task.totalObjects)
        return tr("%1 of %2", "copied 137 of 250")
            .arg(QString::number(task.items.size() - left), QString::number(task.items.size()));
    return tr("%1 of %2", "copied 137 of 250")
        .arg(QString::number(task.doneObjects()), QString::number(task.totalObjects));
}

QStringList TransferTexts::rowKinds()
{
    return {tr("Copying"), tr("Moving"), tr("Copied"), tr("Moved"), tr("Not copied"), tr("Not moved"),
            tr("Deleting"), tr("Deleted"), tr("Not deleted"),
            tr("Undoing"), tr("Undone"), tr("Not undone"),
            tr("Redoing"), tr("Redone"), tr("Not redone"),
            tr("Downloading", "a copy that gets the files from the cloud")};
}

QStringList TransferTexts::widestBytes()
{
    // The unit with the widest letters is not known here.
    QStringList texts{tr("counting…")};
    for (const qint64 unit : {qint64(1) << 10, qint64(1) << 20, qint64(1) << 30}) {
        const QString most = size(unit * 9999 / 10);
        texts << tr("%1 of %2", "bytes").arg(most, most);
    }
    return texts;
}

QString TransferTexts::widestPercent()
{
    return tr("%1%").arg(100);
}

QString TransferTexts::widestLeft()
{
    return duration(59 * 60);
}

QString TransferTexts::filesAndFolders(qint64 files, qint64 folders)
{
    const QString f = tr("%n file(s)", "what is deleted", static_cast<int>(files));
    const QString d = tr("%n folder(s)", "what is deleted", static_cast<int>(folders));
    if (files > 0 && folders > 0)
        return tr("%1 and %2", "3 files and 1 folder").arg(f, d);
    return folders > 0 ? d : f;
}

QString TransferTexts::deleteRoute(const core::TransferTaskInfo &task, const QString &what)
{
    const bool forGood = task.forGood
                         || (task.group(ResultGroup::DeletedForGood).objects() > 0
                             && task.group(ResultGroup::Done).objects() == 0);
    return (forGood ? tr("%1 from “%2” for good") : tr("%1 from “%2” to the Trash"))
        .arg(what, core::folderName(task.targetFolder));
}

QString TransferTexts::alsoForGood(const core::ResultGroupInfo &group)
{
    return tr("for good: %1", "Deleted to the Trash: 12 files, for good: 1 file")
        .arg(filesAndFolders(group.files, group.folders));
}

QString TransferTexts::notDeleted(const core::TransferTaskInfo &task)
{
    return task.failures.size() == 1 ? failureSentence(task.failures.first()) : failureSummary(task);
}

QString TransferTexts::failureSentence(const core::TransferFailure &failure)
{
    using core::TransferErrorKind;
    using core::platform::SystemErrorCause;
    const QString name = QFileInfo(failure.object()).fileName();
    switch (failure.kind) { // undo and redo
    case TransferErrorKind::ChangedSince:
        return tr("“%1” was changed after that").arg(name);
    case TransferErrorKind::PlaceTaken:
        return tr("“%1” is already in “%2”", "another file has its name there")
            .arg(name, core::folderName(QFileInfo(failure.object()).absolutePath()));
    case TransferErrorKind::PlaceMissing:
        return tr("the folder where “%1” was is no longer there").arg(name);
    case TransferErrorKind::DiskGone:
        return tr("the disk with “%1” is not connected").arg(name);
    case TransferErrorKind::NotInTrash:
        return tr("“%1” is no longer in the Trash").arg(name);
    case TransferErrorKind::FolderNotEmpty:
        return tr("the folder “%1” already has files in it").arg(name);
    case TransferErrorKind::ReplacedForGood:
        return tr("the old version of “%1” is deleted for good").arg(name);
    case TransferErrorKind::ReplacedNotInTrash:
        return tr("the old version of “%1” is no longer in the Trash").arg(name);
    default:
        break;
    }
    if (failure.cause == SystemErrorCause::InUse)
        return tr("“%1” is open in another program").arg(name);
    if (failure.cause == SystemErrorCause::NoAccess)
        return tr("no access to “%1”").arg(name);
    if (failure.kind == TransferErrorKind::SourceMissing)
        return tr("“%1” is no longer there").arg(name);
    return tr("“%1”: %2", "a file and why it was not deleted").arg(name, shortReason(failure));
}

QString TransferTexts::notDeletedObjects(const core::TransferTaskInfo &task)
{
    const core::ResultGroupInfo &failed = task.group(ResultGroup::Failed);
    return tr("%1 from “%2”", "what was not deleted, and its folder")
        .arg(filesAndFolders(failed.files, failed.folders), core::folderName(task.targetFolder));
}

TransferTexts::Line TransferTexts::deleteResult(const core::TransferTaskInfo &task)
{
    const bool any = task.doneObjects() > 0;
    QStringList why;
    const bool several = !any && task.failures.size() > 1; // say what, not only how many
    if (several)
        why << tr("Not deleted: %1").arg(notDeletedObjects(task) + dot() + notDeleted(task));
    else if (!task.failures.isEmpty())
        why << tr("Not deleted: %1").arg(notDeleted(task));
    if (task.state == TransferState::Cancelled)
        why << (any || !why.isEmpty() ? youCancelled() : tr("Not deleted: %1").arg(youCancelled()));
    if (!any)
        return Line::of(why.join(dot()));
    const core::ResultGroupInfo &done = task.group(ResultGroup::Done);
    const core::ResultGroupInfo &tooLarge = task.group(ResultGroup::DeletedForGood);
    const core::ResultGroupInfo &first = done.objects() > 0 ? done : tooLarge;
    const bool forGood = task.forGood || done.objects() == 0;
    const QString what = task.items.size() == 1 ? quoted(itemName(task)) : filesAndFolders(first.files, first.folders);
    Line line = Line::of((forGood ? tr("Deleted for good: %1") : tr("Deleted to the Trash: %1")).arg(what));
    if (done.objects() > 0 && tooLarge.objects() > 0)
        line.rest += dot() + alsoForGood(tooLarge);
    if (!why.isEmpty())
        line.rest += dot() + why.join(dot());
    return line;
}

TransferTexts::Row TransferTexts::deleteRow(const core::TransferTaskInfo &task)
{
    Row row;
    row.state = stateOf(task);
    row.toolTip = toolTip(task);
    if (!core::isFinishedTransferState(task.state)) {
        row.kind = tr("Deleting");
        addProgress(task, row);
        return row;
    }
    row.names = placeNames(task);
    const core::ResultGroupInfo &done = task.group(ResultGroup::Done);
    const core::ResultGroupInfo &tooLarge = task.group(ResultGroup::DeletedForGood);
    const core::ResultGroupInfo &first = done.objects() > 0 ? done : tooLarge;
    const bool any = task.doneObjects() > 0;
    row.kind = any ? tr("Deleted") : tr("Not deleted");
    row.details = hasDetails(task);
    if (row.state == State::Failed)
        row.tone = Row::Tone::Bad;
    QStringList why;
    if (!task.failures.isEmpty())
        why << notDeleted(task);
    if (task.state == TransferState::Cancelled)
        why << youCancelled();
    if (task.hasFailed()) {
        const core::ResultGroupInfo &failed = task.group(ResultGroup::Failed);
        const QString subject = any                        ? ofAll(task)
                                : task.failures.size() > 1 ? filesAndFolders(failed.files, failed.folders)
                                                           : QString(); // the reason names it
        setFailedWhat(task, subject, why.join(dot()), row);
        return row;
    }
    if (!any) {
        row.what = why.join(dot());
        return row;
    }
    row.what = deleteRoute(task, task.doneObjects() < task.totalObjects ? ofAll(task)
                                 : task.items.size() == 1               ? quoted(itemName(task))
                                                                        : filesAndFolders(first.files, first.folders));
    if (done.objects() > 0 && tooLarge.objects() > 0)
        row.what += dot() + alsoForGood(tooLarge);
    if (!why.isEmpty()) {
        const QString tail = dot() + why.join(dot());
        row.what += tail;
        row.tail = tail.size();
    }
    return row;
}

QString TransferTexts::undoLink()
{
    return tr("Undo", "after the result line");
}

QString TransferTexts::redoLink()
{
    return tr("Redo the action", "after the result line of an undo");
}

QString TransferTexts::stepName(const core::ActionStep &step)
{
    const QString what = step.name.isEmpty() ? filesAndFolders(step.files(), step.folders()) : quoted(step.name);
    switch (step.kind) {
    case core::ActionKind::Copy:
        return tr("copy %1", "Undo: copy 12 files").arg(what);
    case core::ActionKind::Move:
        return tr("move %1", "Undo: move 12 files").arg(what);
    case core::ActionKind::Delete:
        return tr("delete %1", "Undo: delete 12 files").arg(what);
    case core::ActionKind::Rename:
        return tr("rename “%1” to “%2”", "Undo: rename …").arg(step.name, step.newName);
    case core::ActionKind::NewFolder:
        return tr("create the folder “%1”", "Undo: create …").arg(step.name);
    case core::ActionKind::NewFile:
        return tr("create the file “%1”", "Undo: create …").arg(step.name);
    }
    return {};
}

QString TransferTexts::stepCommand(const core::ActionStep *step, bool redo)
{
    if (!step)
        return redo ? tr("Redo", "the menu") : tr("Undo", "the menu");
    return (redo ? tr("Redo: %1") : tr("Undo: %1")).arg(stepName(*step));
}

QString TransferTexts::nothingToDo(bool redo)
{
    return redo ? tr("Nothing to redo") : tr("Nothing to undo");
}

QString TransferTexts::stepBusy(bool redo)
{
    return (redo ? tr("Not redone: %1") : tr("Not undone: %1"))
        .arg(tr("the previous undo or redo is still running"));
}

QString TransferTexts::stepReasons(const core::TransferTaskInfo &task)
{
    QStringList why;
    if (!task.failures.isEmpty())
        why << (task.failures.size() == 1 ? failureSentence(task.failures.first()) : failureSummary(task));
    if (task.state == TransferState::Cancelled)
        why << youCancelled();
    return why.join(dot());
}

TransferTexts::Line TransferTexts::stepResult(const core::TransferTaskInfo &task)
{
    const bool redo = task.kind == core::TransferKind::Redo;
    const QString why = stepReasons(task);
    if (task.doneObjects() == 0) {
        // One reason names its object; several need to say of what.
        const QString what = task.failures.size() > 1 ? stepName(task.step) + dot() + why : why;
        return Line::of((redo ? tr("Not redone: %1") : tr("Not undone: %1")).arg(what));
    }
    if (why.isEmpty())
        return Line::of((redo ? tr("Redone: %1") : tr("Undone: %1")).arg(stepName(task.step)));
    return {redo ? tr("Redone") : tr("Undone"), QLatin1Char(' ') + ofAll(task) + dot() + why};
}

TransferTexts::Row TransferTexts::stepRow(const core::TransferTaskInfo &task)
{
    const bool redo = task.kind == core::TransferKind::Redo;
    Row row;
    row.state = stateOf(task);
    row.toolTip = toolTip(task);
    if (!core::isFinishedTransferState(task.state)) {
        row.kind = redo ? tr("Redoing") : tr("Undoing");
        addProgress(task, row);
        return row;
    }
    const bool any = task.doneObjects() > 0;
    row.kind = any ? (redo ? tr("Redone") : tr("Undone")) : (redo ? tr("Not redone") : tr("Not undone"));
    row.details = hasDetails(task);
    if (row.state == State::Failed)
        row.tone = Row::Tone::Bad;
    row.names = placeNames(task);
    row.what = places(task);
    row.places = row.what.size();
    const QString why = stepReasons(task);
    if (!why.isEmpty()) {
        if (any)
            row.what += dot() + ofAll(task);
        row.what += dot() + why;
        row.tail = dot().size() + why.size();
    }
    return row;
}

TransferTexts::State TransferTexts::stateOf(const core::TransferTaskInfo &task)
{
    if (transferNeedsDecision(task))
        return State::Waiting;
    if (core::isFinishedTransferState(task.state))
        return task.hasFailed() ? State::Failed : State::Done; // skipped or cancelled is no failure
    return task.state == TransferState::Running ? State::Running : State::Waiting;
}

TransferTexts::Row TransferTexts::row(const core::TransferTaskInfo &task)
{
    if (isDelete(task))
        return deleteRow(task);
    if (task.takesStep())
        return stepRow(task);
    const bool copy = isCopy(task);
    Row row;
    row.state = stateOf(task);
    row.toolTip = toolTip(task);
    if (!core::isFinishedTransferState(task.state)) {
        row.kind = copy ? tr("Copying") : tr("Moving");
        addProgress(task, row);
        return row;
    }
    if (row.state == State::Failed)
        row.tone = Row::Tone::Bad;
    row.details = hasDetails(task);
    row.names = placeNames(task);
    const Outcome outcome = outcomeOf(task);
    row.kind = outcome.any ? (copy ? tr("Copied") : tr("Moved")) : (copy ? tr("Not copied") : tr("Not moved"));
    if (task.hasFailed() && (outcome.any || !outcome.object.isEmpty())) {
        setFailedWhat(task, outcome.any ? ofAll(task) : outcome.object, outcome.why, row);
        return row;
    }
    if (!outcome.any) {
        row.what = outcome.subject.isEmpty()
                       ? outcome.why
                       : tr("%1: %2", "what was not copied, and why").arg(outcome.subject, outcome.why);
        return row;
    }
    row.what = outcome.rowSubject;
    if (!outcome.why.isEmpty()) {
        const QString why = dot() + outcome.why;
        row.what += why;
        row.tail = why.size();
    }
    return row;
}

void TransferTexts::setFailedWhat(const core::TransferTaskInfo &task, const QString &subject, const QString &why,
                                  Row &row)
{
    row.what = places(task);
    row.places = row.what.size();
    if (!subject.isEmpty())
        row.what += dot() + subject;
    row.what += dot() + why;
    row.tail = dot().size() + why.size();
}

void TransferTexts::addProgress(const core::TransferTaskInfo &task, Row &row)
{
    // The places first: where there is no room, the counts are cut, not they (024-fix-1).
    row.what = places(task);
    row.places = row.what.size();
    row.names = placeNames(task);
    if (!task.takesStep()) // its name says it
        row.what += dot() + (task.kindsKnown ? objectCount(task.folderCount, task.fileCount)
                                             : tr("%n object(s)", "what is copied; files or folders", static_cast<int>(task.fileCount)));
    if (transferNeedsDecision(task) || task.trashQuestion)
        row.tone = Row::Tone::Waiting;
    if (task.trashQuestion) {
        const QString why = dot() + tr("waits for your answer");
        row.what += why;
        row.tail = why.size();
        return;
    }
    if (task.state == TransferState::Queued) {
        const QString why =
            dot() + (task.waitsForFolders ? tr("waits: these folders are already in use") : tr("queued"));
        row.what += why;
        row.tail = why.size();
        return;
    }
    if (task.state == TransferState::Paused) {
        const QString why = dot() + tr("paused");
        row.what += why;
        row.tail = why.size();
    }
    if (task.counting) {
        row.bytes = tr("counting…");
        return;
    }
    if (task.totalBytes > 0)
        row.bytes = tr("%1 of %2", "bytes").arg(size(task.doneBytes), size(task.totalBytes));
    row.percent = tr("%1%").arg(percent(task));
    if (task.state != TransferState::Running)
        return;
    if (task.secondsLeft)
        row.left = duration(*task.secondsLeft);
    if (task.downloadsFrom) { // why it is slower than a copy (task 029)
        row.kind = tr("Downloading", "a copy that gets the files from the cloud");
        const QString cloud = fromCloud(*task.downloadsFrom) + dot();
        row.what.prepend(cloud);
        row.places += cloud.size();
    }
}

QString TransferTexts::fromCloud(const QString &name)
{
    return name.isEmpty() ? tr("from the cloud", "Downloading …")
                          : tr("from %1", "Downloading from OneDrive").arg(name);
}

QString TransferTexts::toolTip(const core::TransferTaskInfo &task)
{
    if (task.problem && task.problem->kind == core::TransferProblem::Kind::IntoItself)
        return QDir::toNativeSeparators(task.problem->path);
    QString text = QDir::toNativeSeparators(task.takesStep() ? task.targetFolder : sourceFolder(task));
    if (!isDelete(task) && !task.takesStep())
        text = tr("%1 → %2").arg(text, QDir::toNativeSeparators(task.targetFolder));
    if (task.state != TransferState::Running && task.state != TransferState::Paused)
        return text;
    if (!task.currentFile.isEmpty())
        text += QLatin1Char('\n') + QDir::toNativeSeparators(task.currentFile);
    if (task.state == TransferState::Running && task.bytesPerSecond > 0)
        text += QLatin1Char('\n') + speed(task.bytesPerSecond);
    return text;
}

QString TransferTexts::detailsLink()
{
    return tr("Details", "the result line: the reasons behind it");
}

QString TransferTexts::retryLink()
{
    return tr("Retry", "after the result line");
}

// ---------------------------------------------------------------- the status bar

QString TransferTexts::waitingFor(const core::TransferTaskInfo &task)
{
    const bool copy = isCopy(task);
    const core::TransferQuestion &question = *task.question;
    if (question.files.size() == 1)
        return (copy ? tr("copying “%1”, a file with this name is already there")
                     : tr("moving “%1”, a file with this name is already there"))
            .arg(core::folderName(question.files.first().source));
    const QString from = core::shortFolderNames(sourceFolder(task), task.targetFolder).first;
    if (question.identical)
        return (question.folders.size() == 1 ? tr("copying from “%1”, the folder is already there")
                                             : tr("copying from “%1”, the folders are already there"))
            .arg(from);
    return (copy ? tr("copying from “%1”, files with the same names") : tr("moving from “%1”, files with the same names"))
        .arg(from);
}

TransferTexts::Row TransferTexts::severalTasks(const QList<const core::TransferTaskInfo *> &active, int *progress)
{
    // The one at work first; the others wait.
    const core::TransferTaskInfo *first = active.first();
    for (const core::TransferTaskInfo *task : active) {
        if (first->state != TransferState::Running && task->state == TransferState::Running)
            first = task;
    }
    const bool downloads = first->state == TransferState::Running && first->downloadsFrom;
    const QString work = downloads ? tr("downloading %1", "one of several tasks: downloading from OneDrive")
                                         .arg(fromCloud(*first->downloadsFrom))
                         : first->kind == core::TransferKind::Undo   ? tr("undoing", "one of several tasks")
                         : first->kind == core::TransferKind::Redo ? tr("redoing", "one of several tasks")
                         : isDelete(*first) ? tr("deleting", "one of several tasks")
                         : isCopy(*first) ? tr("copying", "one of several tasks")
                                          : tr("moving", "one of several tasks");
    QString others = tr("%n more wait", nullptr, static_cast<int>(active.size() - 1));
    if (active.size() == 2) {
        const core::TransferTaskInfo &other = *(active.first() == first ? active.last() : active.first());
        others = other.kind == core::TransferKind::Undo   ? tr("undoing waits")
                 : other.kind == core::TransferKind::Redo ? tr("redoing waits")
                 : isDelete(other) ? tr("deleting waits") : isCopy(other) ? tr("copying waits") : tr("moving waits");
    }
    Row row;
    row.state = stateOf(*first);
    row.kind = tr("%n task(s)", nullptr, static_cast<int>(active.size()));
    row.what = places(*first);
    row.places = row.what.size();
    row.names = placeNames(*first);
    row.what += dot() + tr("%1; %2", "what runs; what waits").arg(work, others);
    // The sizes known so far: a queued task is counted when it starts.
    core::TransferTaskInfo sum;
    sum.counting = first->counting;
    QStringList toolTips;
    for (const core::TransferTaskInfo *task : active) {
        sum.doneBytes += task->doneBytes;
        sum.totalBytes += task->totalBytes;
        sum.doneFiles += task->doneFiles;
        sum.totalFiles += task->totalFiles;
        toolTips << toolTip(*task);
    }
    row.toolTip = toolTips.join(QLatin1Char('\n'));
    *progress = 0;
    if (first->state == TransferState::Queued)
        return row;
    if (sum.counting) {
        row.bytes = tr("counting…");
        return row;
    }
    *progress = percent(sum);
    if (sum.totalBytes > 0)
        row.bytes = tr("%1 of %2", "bytes").arg(size(sum.doneBytes), size(sum.totalBytes));
    row.percent = tr("%1%").arg(*progress);
    if (first->state == TransferState::Running && first->secondsLeft)
        row.left = duration(*first->secondsLeft);
    return row;
}

TransferTexts::Status TransferTexts::status(const QList<core::TransferTaskInfo> &tasks, quint64 result)
{
    const core::TransferTaskInfo *waiting = nullptr;
    const core::TransferTaskInfo *finished = nullptr;
    QList<const core::TransferTaskInfo *> active;
    for (const core::TransferTaskInfo &task : tasks) {
        if (!waiting && transferNeedsDecision(task))
            waiting = &task;
        if (core::isActiveTransferState(task.state))
            active << &task;
        else if (result != 0 && task.id == result)
            finished = &task;
    }
    Status status;
    status.active = static_cast<int>(active.size());
    if (waiting) {
        status.state = State::Waiting;
        status.line = {tr("Waits for your answer:"), QLatin1Char(' ') + waitingFor(*waiting)};
        status.names = placeNames(*waiting);
        status.toolTip = toolTip(*waiting);
        status.task = waiting->id;
    } else if (!active.isEmpty()) {
        const core::TransferTaskInfo &first = *active.first();
        status.columns = true;
        status.task = first.id;
        if (active.size() == 1) {
            status.row = row(first);
            status.progress = first.state == TransferState::Queued ? 0 : std::max(0, percent(first));
        } else {
            status.row = severalTasks(active, &status.progress);
        }
        status.state = status.row.state;
    } else if (finished) {
        status.state = stateOf(*finished);
        status.line = resultLine(*finished);
        status.names = placeNames(*finished);
        status.toolTip = toolTip(*finished);
        status.details = hasDetails(*finished);
        status.retry = finished->canRetry();
        status.close = finished->hasFailed();
        status.task = finished->id;
    }
    return status;
}

// ---------------------------------------------------------------- results and failures

QString TransferTexts::doneSubject(const core::TransferTaskInfo &task)
{
    const QList<ResultGroup> groups = groupsOf(task);
    qint64 files = 0;
    qint64 folders = 0;
    for (const ResultGroup group : groups) {
        files += task.group(group).files;
        folders += task.group(group).folders;
    }
    const QString count = filesAndFolders(files, folders);
    if (!task.items.isEmpty() && task.items.first().beside) { // F5 into the same folder
        if (task.items.size() == 1 && task.publishedNames.size() == 1)
            return tr("“%1” as “%2” in “%3”")
                .arg(itemName(task), task.publishedNames.first(), core::folderName(task.targetFolder));
        return tr("%1 next to the originals, as “name (2)”").arg(count);
    }
    if (groups == QList{ResultGroup::Separate})
        return task.separateFolders.size() == 1 ? tr("%1 to the new folder “%2”").arg(count, task.separateFolders.first())
                                                : tr("%1 to new folders").arg(count);
    if (!isOne(task))
        return withRoute(task, count);
    const ResultGroup only = groups.value(0, ResultGroup::Done);
    if (only == ResultGroup::SameRemoved)
        return quoted(nameIn(task, only)); // the reason names the folder
    if (only == ResultGroup::Numbered && task.numberedNames.size() == 1)
        return tr("“%1” as “%2”").arg(nameIn(task, only), task.numberedNames.first());
    return tr("“%1” to “%2”", "a file and its new folder")
        .arg(only == ResultGroup::Done ? itemName(task) : nameIn(task, only), core::folderName(task.targetFolder));
}

QString TransferTexts::failureReason(const core::TransferTaskInfo &task)
{
    if (task.failures.size() != 1)
        return failureSummary(task);
    const core::TransferFailure &failure = task.failures.first();
    return tr("“%1”: %2", "a file and why it was not copied")
        .arg(core::folderName(failure.object()), shortReason(failure));
}

QString TransferTexts::reason(const core::TransferTaskInfo &task, ResultGroup group, bool alone)
{
    const bool one = task.group(group).objects() == 1;
    const QString count = QString::number(task.group(group).objects());
    switch (group) {
    case ResultGroup::Done:
    case ResultGroup::Separate:
    case ResultGroup::DeletedForGood:
        return {};
    case ResultGroup::SameRemoved:
        if (isOne(task))
            return tr("the same file was already in “%1”, the extra copy is removed")
                .arg(core::folderName(task.targetFolder));
        return one ? tr("1 was already there, the extra copy is removed")
                   : tr("%1 were already there, the extra copies are removed").arg(count);
    case ResultGroup::ReplacedToTrash:
    case ResultGroup::ReplacedDeleted:
    case ResultGroup::ReplacedOlderToTrash:
    case ResultGroup::ReplacedOlderDeleted: {
        const bool trash = group == ResultGroup::ReplacedToTrash || group == ResultGroup::ReplacedOlderToTrash;
        const QString old = trash ? (one ? tr("the old one is in the Trash") : tr("the old ones are in the Trash"))
                                  : (one ? tr("the old one is deleted for good") : tr("the old ones are deleted for good"));
        if (isOne(task))
            return old;
        return (alone ? tr("%1 replaced, %2", "20 replaced, the old ones are in the Trash")
                      : tr("%1 replaced (%2)", "20 replaced (the old ones are in the Trash)"))
            .arg(count, old);
    }
    case ResultGroup::Numbered:
        if (isOne(task) && task.numberedNames.size() == 1)
            return {}; // said already: "«a» як «a (2)»"
        return one && task.numberedNames.size() == 1 ? tr("1 as “%1”").arg(task.numberedNames.first())
                                                     : tr("%1 as “name (2)”").arg(count);
    case ResultGroup::KeptExisting:
        return tr("%1 you skipped", "a count").arg(count);
    case ResultGroup::ExistingNewer:
        return one ? tr("1 is newer there") : tr("%1 are newer there").arg(count);
    case ResultGroup::AlreadyThere:
        return one ? tr("1 was already there, the same") : tr("%1 were already there, the same").arg(count);
    case ResultGroup::SamePlace:
        return one ? tr("1 is already in this place") : tr("%1 are already in this place").arg(count);
    case ResultGroup::NotRegular:
        return one ? tr("1 is not a regular file") : tr("%1 are not regular files").arg(count);
    case ResultGroup::IntoItself:
        if (one)
            return intoItself(task, nameIn(task, group));
        return isCopy(task) ? tr("%1 folders cannot be copied into themselves").arg(count)
                            : tr("%1 folders cannot be moved into themselves").arg(count);
    case ResultGroup::Cancelled:
        return youCancelled();
    case ResultGroup::Failed:
        return failureReason(task);
    }
    return {};
}

QStringList TransferTexts::reasons(const core::TransferTaskInfo &task)
{
    // As in the mockup: what was done in another way, what was there, what was left.
    static constexpr ResultGroup kOrder[] = {
        ResultGroup::SameRemoved,          ResultGroup::ReplacedToTrash,      ResultGroup::ReplacedDeleted,
        ResultGroup::ReplacedOlderToTrash, ResultGroup::ReplacedOlderDeleted, ResultGroup::Numbered,
        ResultGroup::AlreadyThere,         ResultGroup::SamePlace,            ResultGroup::KeptExisting,
        ResultGroup::ExistingNewer,        ResultGroup::NotRegular,           ResultGroup::IntoItself,
        ResultGroup::Failed,               ResultGroup::Cancelled,
    };
    QList<ResultGroup> found;
    for (const ResultGroup group : kOrder) {
        if (task.group(group).objects() > 0)
            found << group;
    }
    // "Замінити лише старіші" with two more reasons: why the others stayed matters more.
    if (found.size() > 2)
        found.removeIf([](ResultGroup group) {
            return group == ResultGroup::ReplacedOlderToTrash || group == ResultGroup::ReplacedOlderDeleted;
        });
    QStringList texts;
    for (const ResultGroup group : std::as_const(found))
        texts << reason(task, group, found.size() == 1);
    texts.removeAll(QString());
    return texts;
}

QString TransferTexts::onlyReason(const core::TransferTaskInfo &task, ResultGroup group)
{
    const bool one = task.group(group).objects() == 1;
    switch (group) {
    case ResultGroup::KeptExisting:
        return tr("you skipped", "why it was not copied");
    case ResultGroup::ExistingNewer:
        return one ? tr("the one there is newer") : tr("the ones there are newer");
    case ResultGroup::SamePlace:
        return sameFolder();
    case ResultGroup::NotRegular:
        return one ? tr("not a regular file") : tr("not regular files");
    case ResultGroup::IntoItself:
        return reason(task, group, true);
    case ResultGroup::Failed:
        return task.failures.size() == 1 ? shortReason(task.failures.first()) : failureSummary(task);
    default:
        return {};
    }
}

TransferTexts::Outcome TransferTexts::outcomeOf(const core::TransferTaskInfo &task)
{
    Outcome outcome;
    if (task.state == TransferState::Failed) { // it did not start
        outcome.why = problem(task);
        if (task.problem && task.problem->kind != core::TransferProblem::Kind::IntoItself) { // that names the folder
            outcome.object = objectCount(task.folderCount, task.fileCount);
            outcome.subject = withRoute(task, objects(task));
        }
        return outcome;
    }
    outcome.any = task.doneObjects() > 0;
    if (outcome.any) {
        const bool all = task.doneObjects() >= task.totalObjects;
        outcome.subject = all ? doneSubject(task) : ofAll(task);
        outcome.rowSubject = all ? outcome.subject : withRoute(task, outcome.subject);
        outcome.why = reasons(task).join(QStringLiteral(", "));
        return outcome;
    }
    const QList<ResultGroup> groups = groupsOf(task);
    if (groups.isEmpty() || groups == QList{ResultGroup::Cancelled}) {
        outcome.why = youCancelled();
        return outcome;
    }
    if (groups == QList{ResultGroup::AlreadyThere}) {
        const QString place = core::folderName(task.targetFolder);
        outcome.why = task.items.size() != 1 ? tr("everything is already in “%1”, exactly the same").arg(place)
                      : task.folderCount > 0
                          ? tr("“%1” is already in “%2”, everything is exactly the same", "a folder").arg(itemName(task), place)
                          : tr("“%1” is already in “%2”, exactly the same", "a file").arg(itemName(task), place);
        return outcome;
    }
    qint64 files = 0;
    qint64 folders = 0;
    for (const ResultGroup group : groups) {
        files += task.group(group).files;
        folders += task.group(group).folders;
    }
    outcome.subject = groups == QList{ResultGroup::Failed} && task.failures.size() == 1
                          ? quoted(core::folderName(task.failures.first().object()))
                      : groups.size() == 1 && isOne(task) ? quoted(nameIn(task, groups.first()))
                                                          : filesAndFolders(files, folders);
    if (task.hasFailed()) {
        outcome.object = outcome.subject;
        outcome.subject = withRoute(task, outcome.object);
    }
    outcome.why = groups.size() == 1 ? onlyReason(task, groups.first()) : reasons(task).join(QStringLiteral(", "));
    return outcome;
}

TransferTexts::Line TransferTexts::resultLine(const core::TransferTaskInfo &task)
{
    if (isDelete(task))
        return deleteResult(task);
    if (task.takesStep())
        return stepResult(task);
    const bool copy = isCopy(task);
    const Outcome outcome = outcomeOf(task);
    QString text;
    if (outcome.any) {
        // A failure names the places too, unless the reason is a folder that names itself.
        text = (copy ? tr("Copied %1") : tr("Moved %1"))
                   .arg(task.failures.isEmpty() ? outcome.subject : outcome.rowSubject);
        if (!outcome.why.isEmpty())
            text += dot() + outcome.why;
    } else if (outcome.subject.isEmpty()) {
        text = copy ? notCopied(outcome.why) : notMoved(outcome.why);
    } else {
        text = (copy ? tr("Not copied %1:") : tr("Not moved %1:")).arg(outcome.subject) + QLatin1Char(' ') + outcome.why;
    }
    const QString state = outcome.any ? (copy ? tr("Copied") : tr("Moved")) : (copy ? tr("Not copied") : tr("Not moved"));
    qsizetype head = text.startsWith(state) ? state.size() : 0;
    if (head > 0 && text.mid(head).startsWith(QLatin1Char(':')))
        ++head;
    return {text.left(head), text.mid(head)};
}

QString TransferTexts::notCopied(const QString &why)
{
    return tr("Not copied:") + QLatin1Char(' ') + why;
}

QString TransferTexts::notMoved(const QString &why)
{
    return tr("Not moved:") + QLatin1Char(' ') + why;
}

QString TransferTexts::sameFolder()
{
    return tr("it is the same folder");
}

QString TransferTexts::youCancelled()
{
    return tr("you cancelled");
}

bool TransferTexts::hasDetails(const core::TransferTaskInfo &task)
{
    if (task.state != TransferState::Done && task.state != TransferState::Cancelled)
        return false;
    return groupsOf(task).size() > 2 || task.failures.size() > 1;
}

QString TransferTexts::groupTitle(const core::TransferTaskInfo &task, ResultGroup group)
{
    if (isDelete(task)) {
        if (group == ResultGroup::Done)
            return task.forGood ? tr("Deleted for good") : tr("Deleted to the Trash");
        if (group == ResultGroup::DeletedForGood)
            return tr("Deleted for good");
        return group == ResultGroup::Cancelled ? tr("Not deleted: you cancelled")
                                               : tr("Not deleted: an error");
    }
    if (task.takesStep()) {
        const bool redo = task.kind == core::TransferKind::Redo;
        if (group == ResultGroup::Done)
            return redo ? tr("Redone") : tr("Undone");
        if (group == ResultGroup::Cancelled)
            return (redo ? tr("Not redone: %1") : tr("Not undone: %1")).arg(youCancelled());
        return redo ? tr("Not redone") : tr("Not undone");
    }
    const bool copy = isCopy(task);
    const bool one = task.group(group).objects() == 1;
    switch (group) {
    case ResultGroup::Done:
        return copy ? tr("Copied as new") : tr("Moved as new");
    case ResultGroup::SameRemoved:
        return one ? tr("Moved: the same one was already there, the extra copy is removed")
                   : tr("Moved: the same were already there, the extra copies are removed");
    case ResultGroup::ReplacedToTrash:
        if (one)
            return copy ? tr("Copied, replacing (the old one is in the Trash)")
                        : tr("Moved, replacing (the old one is in the Trash)");
        return copy ? tr("Copied, replacing (the old ones are in the Trash)")
                    : tr("Moved, replacing (the old ones are in the Trash)");
    case ResultGroup::ReplacedDeleted:
        if (one)
            return copy ? tr("Copied, replacing (the old one is deleted for good)")
                        : tr("Moved, replacing (the old one is deleted for good)");
        return copy ? tr("Copied, replacing (the old ones are deleted for good)")
                    : tr("Moved, replacing (the old ones are deleted for good)");
    case ResultGroup::ReplacedOlderToTrash:
        return copy ? tr("Copied, replacing older ones (the old ones are in the Trash)")
                    : tr("Moved, replacing older ones (the old ones are in the Trash)");
    case ResultGroup::ReplacedOlderDeleted:
        return copy ? tr("Copied, replacing older ones (the old ones are deleted for good)")
                    : tr("Moved, replacing older ones (the old ones are deleted for good)");
    case ResultGroup::Numbered:
        if (one && task.numberedNames.size() == 1)
            return tr("Kept both: the new one as “%1”").arg(task.numberedNames.first());
        return tr("Kept both: the new ones as “name (2)”");
    case ResultGroup::Separate:
        if (task.separateFolders.size() == 1)
            return (copy ? tr("Copied to the new folder “%1”") : tr("Moved to the new folder “%1”"))
                .arg(task.separateFolders.first());
        return copy ? tr("Copied to new folders") : tr("Moved to new folders");
    case ResultGroup::KeptExisting:
        return copy ? tr("Not copied: you skipped them") : tr("Not moved: you skipped them");
    case ResultGroup::ExistingNewer:
        return copy ? tr("Not copied: the existing ones are newer")
                    : tr("Not moved: the existing ones are newer");
    case ResultGroup::AlreadyThere:
        return copy ? tr("Not copied: exactly the same were already there")
                    : tr("Not moved: exactly the same were already there");
    case ResultGroup::SamePlace:
        return copy ? tr("Not copied: already in this place") : tr("Not moved: already in this place");
    case ResultGroup::NotRegular:
        return copy ? tr("Not copied: not a regular file") : tr("Not moved: not a regular file");
    case ResultGroup::IntoItself:
        return copy ? tr("Not copied: a folder cannot be copied into itself")
                    : tr("Not moved: a folder cannot be moved into itself");
    case ResultGroup::Cancelled:
        return copy ? tr("Not copied: you cancelled") : tr("Not moved: you cancelled");
    case ResultGroup::Failed:
        return copy ? tr("Not copied: an error") : tr("Not moved: an error");
    case ResultGroup::DeletedForGood:
        break; // only a Delete has it
    }
    return {};
}

QString TransferTexts::shortReason(const core::TransferFailure &failure)
{
    if (failure.leftOver.isEmpty())
        return plainReason(failure);
    return tr("%1, the unfinished file “%2” is left there")
        .arg(plainReason(failure), QFileInfo(failure.leftOver).fileName());
}

QString TransferTexts::plainReason(const core::TransferFailure &failure)
{
    using core::TransferErrorKind;
    using core::platform::SystemErrorCause;
    switch (failure.cause) {
    case SystemErrorCause::NoAccess:
        return tr("no access");
    case SystemErrorCause::InUse:
        return tr("in use by another program");
    case SystemErrorCause::DiskFull:
        return tr("the disk is full");
    case SystemErrorCause::BadName:
        return tr("the name is not allowed on this disk");
    case SystemErrorCause::Other:
        break;
    }
    switch (failure.kind) {
    case TransferErrorKind::SourceMissing:
        return tr("no longer there");
    case TransferErrorKind::CannotRead:
        return tr("cannot be read");
    case TransferErrorKind::CannotWrite:
    case TransferErrorKind::CannotCreateFolder:
    case TransferErrorKind::CannotCreateLink:
    case TransferErrorKind::CannotPublish:
        return tr("cannot be written");
    case TransferErrorKind::CannotReplace:
        return tr("the existing one cannot be replaced");
    case TransferErrorKind::CannotMoveToTrash:
        return tr("the existing one cannot go to the Trash");
    case TransferErrorKind::SizeChanged:
        return tr("changed while it was copied");
    case TransferErrorKind::CannotRemoveSource:
    case TransferErrorKind::CannotRemoveMovedFolder:
    case TransferErrorKind::CannotRemoveMovedFile:
        return tr("the original cannot be removed");
    case TransferErrorKind::TooLargeForFat32:
        return tr("larger than 4 GB, too large for this disk");
    case TransferErrorKind::NameNotAllowed:
        return tr("the name is not allowed on this disk");
    case TransferErrorKind::TooLargeForTrash:
        return tr("does not fit in the Trash");
    case TransferErrorKind::PathTooLongForTrash:
        return tr("the path is too long for the Trash");
    case TransferErrorKind::CannotTrash:
        return tr("cannot go to the Trash");
    case TransferErrorKind::CannotDelete:
        return tr("cannot be deleted");
    case TransferErrorKind::NoTrash:
        return tr("this disk has no Trash");
    case TransferErrorKind::ChangedSince:
        return tr("changed after that");
    case TransferErrorKind::PlaceTaken:
        return tr("the place is taken");
    case TransferErrorKind::PlaceMissing:
        return tr("the folder is no longer there");
    case TransferErrorKind::DiskGone:
        return tr("the disk is not connected");
    case TransferErrorKind::NotInTrash:
        return tr("no longer in the Trash");
    case TransferErrorKind::FolderNotEmpty:
        return tr("the folder already has files in it");
    case TransferErrorKind::ReplacedForGood:
        return tr("the old version is deleted for good");
    case TransferErrorKind::ReplacedNotInTrash:
        return tr("the old version is no longer in the Trash");
    case TransferErrorKind::CannotMoveBack:
        return tr("cannot be moved back");
    case TransferErrorKind::CannotRestore:
        return tr("cannot be taken out of the Trash");
    }
    return {};
}

QString TransferTexts::failureSummary(const core::TransferTaskInfo &task)
{
    QStringList reasons; // in the order they came
    QHash<QString, int> counts;
    for (const core::TransferFailure &failure : task.failures) {
        const QString reason = shortReason(failure);
        if (++counts[reason] == 1)
            reasons << reason;
    }
    QStringList parts;
    for (const QString &reason : std::as_const(reasons))
        parts << tr("%1: %2", "2: no access").arg(QString::number(counts.value(reason)), reason);
    return parts.join(QStringLiteral(", "));
}

QString TransferTexts::intoItself(const core::TransferTaskInfo &task, const QString &name)
{
    return (isCopy(task) ? tr("the folder “%1” cannot be copied into itself")
                         : tr("the folder “%1” cannot be moved into itself"))
        .arg(name);
}

QString TransferTexts::problem(const core::TransferTaskInfo &task)
{
    if (!task.problem)
        return {};
    const core::TransferProblem &problem = *task.problem;
    switch (problem.kind) {
    case core::TransferProblem::Kind::NotEnoughSpace:
        if (const QString drive = core::driveName(task.targetFolder); !drive.isEmpty())
            return tr("not enough space on %1 (%2 needed, %3 free)")
                .arg(drive, size(problem.neededBytes), size(problem.availableBytes));
        return tr("not enough space (%1 needed, %2 free)")
            .arg(size(problem.neededBytes), size(problem.availableBytes));
    case core::TransferProblem::Kind::IntoItself:
        return intoItself(task, core::folderName(problem.path));
    case core::TransferProblem::Kind::TargetMissing:
        return tr("the folder “%1” is no longer there").arg(core::folderName(problem.path));
    }
    return {};
}

QString TransferTexts::error(core::TransferErrorKind kind)
{
    using core::TransferErrorKind;
    switch (kind) {
    case TransferErrorKind::SourceMissing:
        return tr("The file is gone");
    case TransferErrorKind::CannotRead:
        return tr("Cannot read the file");
    case TransferErrorKind::CannotWrite:
        return tr("Cannot write to the target");
    case TransferErrorKind::CannotCreateFolder:
        return tr("Cannot create the folder");
    case TransferErrorKind::CannotCreateLink:
        return tr("Cannot create the link");
    case TransferErrorKind::CannotReplace:
        return tr("Cannot replace the existing file");
    case TransferErrorKind::CannotPublish:
        return tr("Cannot give the copy its name");
    case TransferErrorKind::SizeChanged:
        return tr("The file changed while it was copied");
    case TransferErrorKind::CannotRemoveSource:
        return tr("Copied, but the original could not be removed");
    case TransferErrorKind::CannotRemoveMovedFolder:
        return tr("Moved, but the source folder could not be removed");
    case TransferErrorKind::CannotRemoveMovedFile:
        return tr("Moved, but the source file could not be removed");
    case TransferErrorKind::TooLargeForFat32:
        return tr("The file is larger than 4 GB: a FAT32 disk cannot hold it");
    case TransferErrorKind::NameNotAllowed:
        return tr("The name is not allowed on this disk");
    case TransferErrorKind::TooLargeForTrash:
        return tr("Does not fit in the Trash, so it was kept");
    case TransferErrorKind::PathTooLongForTrash:
        return tr("The path is too long for the Trash, so it was kept");
    case TransferErrorKind::CannotMoveToTrash:
        return tr("The existing file could not go to the Trash, so it was kept");
    case TransferErrorKind::CannotTrash:
        return tr("Could not go to the Trash, so it was kept");
    case TransferErrorKind::CannotDelete:
        return tr("Cannot be deleted");
    case TransferErrorKind::NoTrash:
        return tr("This disk has no Trash, so it was kept");
    case TransferErrorKind::ChangedSince:
        return tr("Changed after that, so it was left as it is");
    case TransferErrorKind::PlaceTaken:
        return tr("Something else with this name is in its place");
    case TransferErrorKind::PlaceMissing:
        return tr("The folder where it was is no longer there");
    case TransferErrorKind::DiskGone:
        return tr("The disk is not connected");
    case TransferErrorKind::NotInTrash:
        return tr("It is no longer in the Trash");
    case TransferErrorKind::FolderNotEmpty:
        return tr("The folder already has files in it");
    case TransferErrorKind::ReplacedForGood:
        return tr("The old version is deleted for good, so nothing was changed");
    case TransferErrorKind::ReplacedNotInTrash:
        return tr("The old version is no longer in the Trash, so nothing was changed");
    case TransferErrorKind::CannotMoveBack:
        return tr("Cannot be moved back");
    case TransferErrorKind::CannotRestore:
        return tr("Cannot be taken out of the Trash");
    }
    return {};
}

QString TransferTexts::leftOver(const QString &path)
{
    return tr("An unfinished file is left: %1").arg(path);
}

// ---------------------------------------------------------------- the question card

struct TransferTexts::Summary
{
    bool copy = true;
    int folders = 0; // places with a question
    int different = 0;
    int same = 0;
    int fresh = 0; // names that are not there yet
    int incoming = 0;
    int existingNewer = 0;
    bool allMerged = true; // every place is a folder that exists on both sides
    bool trash = true;
    bool removable = false;
    QString place;        // the existing folder, or the target folder
    QString separateName; // one folder: "9.12.2026 (2)"
    QString numberedName; // one file: "звіт (2).pdf"

    // The same set, updated (3.2), rather than another set with the same names (3.1).
    bool updated() const { return same > 0; }
};

TransferTexts::Summary TransferTexts::summarize(const core::TransferTaskInfo &task)
{
    const core::TransferQuestion &question = *task.question;
    Summary summary;
    summary.copy = isCopy(task);
    summary.trash = question.trash;
    summary.removable = question.removable;
    summary.numberedName = question.numberedName;
    for (const core::ConflictFolder &folder : question.folders) {
        ++summary.folders;
        summary.different += static_cast<int>(folder.fileCount);
        summary.same += static_cast<int>(folder.sameFiles);
        summary.fresh += static_cast<int>(folder.newFiles);
        summary.incoming += static_cast<int>(folder.incomingFiles);
        summary.existingNewer += static_cast<int>(folder.existingNewer);
        summary.allMerged = summary.allMerged && folder.merged();
        summary.place = folder.merged() ? folder.targetPath : task.targetFolder;
        summary.separateName = folder.separateName;
    }
    return summary;
}

QString TransferTexts::forGood()
{
    return tr("will be deleted for good", "the old files, on a disk without a Trash");
}

QString TransferTexts::cardTitle(const Summary &s)
{
    const QString name = core::folderName(s.place);
    if (s.folders > 1)
        return tr("%n folder(s) already have files with the same names:", nullptr, s.folders);
    if (s.updated()) {
        const QString drive = core::driveName(s.place);
        if (drive.isEmpty())
            return tr("“%1” already has a copy. Compared with it:").arg(name);
        return tr("“%1” on drive %2 already has a copy. Compared with it:").arg(name, drive);
    }
    if (s.allMerged)
        return tr("The folder “%1” is already in “%2”. It has:")
            .arg(name, core::folderName(QFileInfo(s.place).absolutePath()));
    return tr("“%1” already has files with the same names:").arg(name);
}

QString TransferTexts::cardNote(const Summary &s)
{
    // Only what waits is named: files chosen directly do not hold the rest of the folder.
    if (!s.allMerged)
        return s.copy ? tr("Until you decide, files with the same names are not copied. "
                           "Escape or “Cancel” change nothing.")
                      : tr("Until you decide, files with the same names are not moved. "
                           "Escape or “Cancel” change nothing.");
    if (s.folders > 1)
        return s.copy ? tr("Until you decide, nothing is copied into these folders. "
                           "Escape or “Cancel” change nothing.")
                      : tr("Until you decide, nothing is moved into these folders. "
                           "Escape or “Cancel” change nothing.");
    return s.copy ? tr("Until you decide, nothing is copied into this folder. "
                       "Escape or “Cancel” change nothing.")
                  : tr("Until you decide, nothing is moved into this folder. "
                       "Escape or “Cancel” change nothing.");
}

QList<TransferTexts::Fact> TransferTexts::cardFacts(const Summary &s, const core::ConflictMarkCounts &counts)
{
    const auto files = [](int n) { return tr("%n file(s)", "a count on the card", n); };
    QList<Fact> facts;

    Fact different{files(s.different), {}, Fact::Link::Conflicts};
    if (counts.marked() > 0) {
        QStringList chosen;
        if (counts.replace > 0)
            chosen << tr("%1 to replace").arg(counts.replace);
        if (counts.skip > 0)
            chosen << tr("%1 to skip").arg(counts.skip);
        if (counts.both > 0)
            chosen << tr("%1 to keep both").arg(counts.both);
        const QString marked = QString::number(counts.marked());
        const QString list = chosen.join(QStringLiteral(", "));
        const qint64 rest = s.different - counts.marked();
        different.text =
            rest > 0 ? tr("with the same names: for %1 you chose separately (%2), the other %3 — by the button below.")
                           .arg(marked, list, QString::number(rest))
                     : tr("with the same names: for %1 you chose separately (%2). Press “Continue”.").arg(marked, list);
    } else if (s.updated()) {
        QStringList newer;
        if (s.different > s.existingNewer)
            newer << tr("%n newer here", nullptr, s.different - s.existingNewer);
        if (s.existingNewer > 0)
            newer << tr("%n newer there", nullptr, s.existingNewer);
        different.text = tr("with the same names but another size or date: %1").arg(newer.join(QStringLiteral(", ")));
    } else {
        different.text = tr("with the same names but another size or date (click to decide for each one)");
    }
    facts << different;

    if (s.same > 0)
        facts << Fact{files(s.same),
                      s.copy ? tr("exactly the same (name, size and date): I do not copy them", nullptr, s.same)
                             : tr("exactly the same (name, size and date): already there, so they only go from here",
                                  nullptr, s.same),
                      Fact::Link::None};
    if (s.fresh > 0)
        facts << Fact{files(s.fresh), tr("have names that are not there yet", "after the count of files", s.fresh),
                      Fact::Link::NewNames};
    return facts;
}

QList<ConflictOutcome> TransferTexts::outcomes(const Summary &s)
{
    QList<ConflictOutcome> list{ConflictOutcome::Existing, ConflictOutcome::Incoming, ConflictOutcome::Both};
    if (s.different == 1)
        return list;
    if (s.updated())
        list << ConflictOutcome::Newer;
    else if (s.allMerged)
        list << ConflictOutcome::Separate;
    return list;
}

QString TransferTexts::outcomeButton(ConflictOutcome outcome)
{
    switch (outcome) {
    case ConflictOutcome::Existing:
        return tr("Skip", "the files being copied");
    case ConflictOutcome::Incoming:
        return tr("Replace", "the existing files");
    case ConflictOutcome::Both:
        return tr("Keep both");
    case ConflictOutcome::Newer:
        return tr("Replace only older ones");
    case ConflictOutcome::Separate:
        return tr("As a separate folder");
    case ConflictOutcome::PerFile:
        return tr("Continue");
    }
    return {};
}

QString TransferTexts::noTrashHere(const Summary &s, const QString &sentence)
{
    return (s.removable ? tr("%1 (a USB stick has no Trash).") : tr("%1 (this disk has no Trash).")).arg(sentence);
}

QString TransferTexts::oldOnes(const Summary &s, bool sayWhy)
{
    if (s.trash)
        return tr("The old ones go to the Trash.");
    const QString gone = tr("The old ones %1", "%1: will be deleted for good").arg(forGood());
    return sayWhy ? noTrashHere(s, gone) : gone + QLatin1Char('.');
}

QString TransferTexts::outcomeText(const Summary &s, ConflictOutcome outcome, int marked)
{
    const int rest = s.different - marked; // the rows this button decides for
    QStringList text;
    switch (outcome) {
    case ConflictOutcome::Existing:
        text << (s.copy ? tr("%n file(s) with the same names will not be copied.", nullptr, rest)
                        : tr("%n file(s) with the same names will not be moved.", nullptr, rest));
        if (marked == 0 && !s.updated() && s.fresh > 0)
            text << (s.copy ? tr("Only %n will be copied.", nullptr, s.fresh)
                            : tr("Only %n will be moved.", nullptr, s.fresh));
        break;
    case ConflictOutcome::Incoming:
        if (marked == 0 && s.updated() && s.existingNewer > 0)
            text << tr("%n file(s) with the same names will be replaced, %1.", nullptr, rest)
                        .arg(tr("even %n newer there", nullptr, s.existingNewer));
        else
            text << tr("%n file(s) with the same names will be replaced.", nullptr, rest);
        text << oldOnes(s, marked == 0);
        break;
    case ConflictOutcome::Both:
        text << (s.copy ? tr("%n file(s) with the same names will be copied as “name (2)”.", nullptr, rest)
                        : tr("%n file(s) with the same names will be moved as “name (2)”.", nullptr, rest));
        if (marked == 0)
            text << tr("The existing ones stay unchanged.");
        break;
    case ConflictOutcome::Newer:
        if (marked > 0) {
            text << tr("Of %n file(s), those that are older there will be replaced.", nullptr, rest);
        } else {
            if (s.different > s.existingNewer)
                text << tr("%n older there will be replaced.", nullptr, s.different - s.existingNewer);
            if (s.existingNewer > 0)
                text << tr("%n newer stay.", nullptr, s.existingNewer);
        }
        if (!s.trash && (marked > 0 || s.different > s.existingNewer)) // said before, not after
            text << oldOnes(s, marked == 0);
        break;
    case ConflictOutcome::Separate:
        if (s.folders == 1)
            text << (s.copy ? tr("All %n file(s) will be copied to the new folder “%1”. "
                                 "The existing folder does not change.", nullptr, s.incoming)
                            : tr("All %n file(s) will be moved to the new folder “%1”. "
                                 "The existing folder does not change.", nullptr, s.incoming))
                        .arg(s.separateName);
        else
            text << (s.copy ? tr("All %n file(s) will be copied to new folders next to the existing ones, "
                                 "which do not change.", nullptr, s.incoming)
                            : tr("All %n file(s) will be moved to new folders next to the existing ones, "
                                 "which do not change.", nullptr, s.incoming));
        if (marked > 0)
            text << tr("Your separate choices do not apply here.");
        return text.join(QLatin1Char(' '));
    case ConflictOutcome::PerFile:
        return {};
    }
    if (marked > 0)
        text << tr("The other %n — as you chose separately.", nullptr, marked);
    return text.join(QLatin1Char(' '));
}

QString TransferTexts::oneFileText(const Summary &s, ConflictOutcome outcome)
{
    switch (outcome) {
    case ConflictOutcome::Existing:
        return s.copy ? tr("The file will not be copied. The existing one stays.")
                      : tr("The file will not be moved. The existing one stays.");
    case ConflictOutcome::Incoming:
        if (s.trash)
            return tr("The existing file will be replaced. The old one goes to the Trash.");
        return noTrashHere(s, tr("The existing file will be replaced. The old one %1", "%1: will be deleted for good")
                                  .arg(forGood()));
    case ConflictOutcome::Both:
        return (s.copy ? tr("The new one will be copied as “%1”.") : tr("The new one will be moved as “%1”."))
            .arg(s.numberedName);
    default:
        return {};
    }
}

QString TransferTexts::continueText(const Summary &s, const core::ConflictMarkCounts &counts)
{
    QStringList parts;
    if (counts.replace > 0)
        parts << (s.trash ? tr("%1 will be replaced (the old ones go to the Trash)").arg(counts.replace)
                          : tr("%1 will be replaced (the old ones %2)", "%2: will be deleted for good")
                                .arg(QString::number(counts.replace), forGood()));
    if (counts.skip > 0)
        parts << (s.copy ? tr("%1 will not be copied") : tr("%1 will not be moved")).arg(counts.skip);
    if (counts.both > 0)
        parts << (s.copy ? tr("%1 will be copied as “name (2)”") : tr("%1 will be moved as “name (2)”")).arg(counts.both);
    QString text = tr("As you chose: %1.").arg(parts.join(QStringLiteral(", ")));
    if (s.fresh > 0)
        text += QLatin1Char(' ')
                + (s.copy ? tr("%n with new names will be copied too.", nullptr, s.fresh)
                          : tr("%n with new names will be moved too.", nullptr, s.fresh));
    return text;
}

// All of it is there already, exactly the same (task 024).
TransferTexts::Card TransferTexts::identicalCard(const core::TransferTaskInfo &task)
{
    const QList<core::ConflictFolder> &folders = task.question->folders;
    qint64 same = 0;
    for (const core::ConflictFolder &folder : folders)
        same += folder.sameFiles;
    const int files = static_cast<int>(same);
    const QString place = core::folderName(task.targetFolder);
    const bool one = folders.size() == 1;
    Card card;
    card.title = one ? tr("The folder “%1” is already in “%2”, and everything in it is exactly the same "
                          "(%n file(s): name, size and date).", nullptr, files)
                           .arg(core::folderName(folders.first().targetPath), place)
                     : tr("These folders are already in “%1”, and everything in them is exactly the same "
                          "(%n file(s): name, size and date).", nullptr, files)
                           .arg(place);
    card.question = tr("What to do?");
    card.choices << Choice{ConflictOutcome::Separate, outcomeButton(ConflictOutcome::Separate),
                           one ? tr("A second copy will be made as the new folder “%1”. The existing one does not change.")
                                     .arg(folders.first().separateName)
                               : tr("Second copies will be made as new folders “name (2)”. The existing ones do not change.")}
                 << Choice{ConflictOutcome::Existing, outcomeButton(ConflictOutcome::Existing),
                           tr("Nothing will be copied: everything is already there.")};
    card.note = tr("If the folder has anything new or different, the usual card is shown.");
    return card;
}

TransferTexts::Card TransferTexts::card(const core::TransferTaskInfo &task, const QList<core::KeepVersions> &marks)
{
    Card card;
    if (!transferNeedsDecision(task))
        return card;
    if (task.question->identical)
        return identicalCard(task);
    const Summary s = summarize(task);
    card.note = cardNote(s);
    card.question = tr("What to do?");
    card.oneFile = s.different == 1;
    if (card.oneFile) {
        const QFileInfo existing(task.question->files.first().targetPath);
        card.title = tr("The file “%1” is already in “%2”")
                         .arg(existing.fileName(), core::folderName(existing.absolutePath()));
        for (const ConflictOutcome outcome : outcomes(s))
            card.choices << Choice{outcome, outcomeButton(outcome), oneFileText(s, outcome)};
        return card;
    }
    const core::ConflictMarkCounts counts = core::countMarks(marks);
    const int marked = static_cast<int>(counts.marked());
    card.title = cardTitle(s);
    card.facts = cardFacts(s, counts);
    if (marked >= s.different) { // nothing left for a button to decide
        card.question = tr("You decided for all of them.");
        card.choices << Choice{ConflictOutcome::PerFile, outcomeButton(ConflictOutcome::PerFile),
                               continueText(s, counts)};
        return card;
    }
    if (marked > 0)
        card.question = tr("What to do with the other %1?").arg(s.different - marked);
    for (const ConflictOutcome outcome : outcomes(s))
        card.choices << Choice{outcome, outcomeButton(outcome), outcomeText(s, outcome, marked)};
    return card;
}

// ---------------------------------------------------------------- the list windows

QString TransferTexts::conflictListTitle(qint64 files)
{
    return tr("%n file(s) with the same names: what to do with each", nullptr, static_cast<int>(files));
}

QString TransferTexts::newNamesTitle(qint64 files)
{
    return tr("Files with names that are not there yet (%1)").arg(files);
}

QString TransferTexts::conflictListFooter(const core::ConflictMarkCounts &counts, qint64 files)
{
    if (counts.marked() == 0)
        return tr("Mark only the files that need another action");
    const qint64 rest = files - counts.marked();
    if (rest <= 0)
        return tr("Chosen separately: %1; decided for all").arg(counts.marked());
    return tr("Chosen separately: %1; the other %2 — by the button on the card").arg(counts.marked()).arg(rest);
}

} // namespace duo::app

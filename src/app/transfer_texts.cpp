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
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString TransferTexts::dateTime(const QDateTime &utc)
{
    if (!utc.isValid())
        return {};
    const QLocale locale = QLocale();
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

QString TransferTexts::count(qint64 number)
{
    QString digits = QString::number(number < 0 ? -number : number);
    for (qsizetype at = digits.size() - 3; at > 0; at -= 3)
        digits.insert(at, QChar(0x2009)); // THIN SPACE
    return number < 0 ? QLatin1Char('-') + digits : digits;
}

QString TransferTexts::withCount(QString text, qint64 number)
{
    if (number > -1000 && number < 1000)
        return text;
    const QString plain = QString::number(number);
    const qsizetype at = text.indexOf(plain);
    return at < 0 ? text : text.replace(at, plain.size(), count(number));
}

qsizetype TransferTexts::Row::accent() const
{
    switch (tone) {
    case Tone::Normal:
        return 0;
    case Tone::Waiting:
        return text().size();
    case Tone::Bad:
        return what.isEmpty() ? kind.size() : kind.size() + 1 + places;
    }
    return 0;
}

QString TransferTexts::objects(const core::TransferTaskInfo &task)
{
    const QString folders =
        withCount(tr("%n folder(s)", "what is copied", static_cast<int>(task.folderCount)), task.folderCount);
    const QString files = withCount(tr("%n file(s)", "what is copied", static_cast<int>(task.fileCount)), task.fileCount);
    if (task.folderCount > 0 && task.fileCount > 0)
        return folders + QStringLiteral(", ") + files;
    return task.folderCount > 0 ? folders : files;
}

QString TransferTexts::objectCount(qint64 folders, qint64 files)
{
    const QString d = withCount(tr("%n folder(s)", "how many", static_cast<int>(folders)), folders);
    const QString f = withCount(tr("%n file(s)", "how many", static_cast<int>(files)), files);
    if (folders > 0 && files > 0)
        return d + QStringLiteral(", ") + f;
    return folders > 0 ? d : f;
}

QStringList TransferTexts::placeNames(const core::TransferTaskInfo &task)
{
    QStringList names;
    if (task.takesStep()) {
        for (const QString &name : {task.step.name, task.step.newName}) {
            if (!name.isEmpty())
                names << quoted(name);
        }
        return names;
    }
    if (isOne(task) && core::isFinishedTransferState(task.state))
        names << quoted(itemName(task));
    if (isDelete(task))
        return names << quoted(core::folderName(task.targetFolder));
    const auto [from, to] = core::shortFolderNames(sourceFolder(task), task.targetFolder);
    return names << quoted(from) << quoted(to);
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
        return tr("%1 of %2", "copied 137 of 250").arg(count(task.items.size() - left), count(task.items.size()));
    return tr("%1 of %2", "copied 137 of 250").arg(count(task.doneObjects()), count(task.totalObjects));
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
    const QString f = withCount(tr("%n file(s)", "what is deleted", static_cast<int>(files)), files);
    const QString d = withCount(tr("%n folder(s)", "what is deleted", static_cast<int>(folders)), folders);
    if (files > 0 && folders > 0)
        return tr("%1 and %2", "3 files and 1 folder").arg(f, d);
    return folders > 0 ? d : f;
}

QString TransferTexts::alsoForGood(const core::ResultGroupInfo &group)
{
    return tr("for good: %1", "Deleted to the Trash: 12 files, for good: 1 file")
        .arg(filesAndFolders(group.files, group.folders));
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

TransferTexts::State TransferTexts::stateOf(const core::TransferTaskInfo &task)
{
    if (transferNeedsDecision(task))
        return State::Waiting;
    if (core::isFinishedTransferState(task.state)) // skipped or cancelled is no failure
        return task.state != TransferState::Cancelled && task.hasFailed() ? State::Failed : State::Done;
    return task.state == TransferState::Running ? State::Running : State::Waiting;
}

TransferTexts::Row TransferTexts::row(const core::TransferTaskInfo &task)
{
    Row row;
    row.state = stateOf(task);
    row.toolTip = toolTip(task);
    if (!core::isFinishedTransferState(task.state)) {
        row.kind = task.kind == core::TransferKind::Undo   ? tr("Undoing")
                   : task.kind == core::TransferKind::Redo ? tr("Redoing")
                   : isDelete(task)                        ? tr("Deleting")
                   : isCopy(task)                          ? tr("Copying")
                                                           : tr("Moving");
        addProgress(task, row);
        return row;
    }
    const Result result = finishedResult(task);
    row.kind = result.colon ? result.verdict + QLatin1Char(':') : result.verdict;
    row.names = placeNames(task);
    row.details = hasDetails(task);
    row.tone = result.accent ? Row::Tone::Bad : Row::Tone::Normal;
    row.what = result.places;
    row.places = row.what.size();
    if (!result.numbers.isEmpty())
        row.what += dot() + result.numbers;
    if (const QString why = result.reason(); !why.isEmpty()) {
        row.what += dot() + why;
        row.tail = dot().size() + why.size();
    }
    return row;
}

void TransferTexts::addProgress(const core::TransferTaskInfo &task, Row &row)
{
    // The places first: where there is no room, the counts are cut, not they (024-fix-1).
    row.what = places(task);
    row.places = row.what.size();
    row.names = placeNames(task);
    if (!task.takesStep()) // its name says it
        row.what += dot() + (task.kindsKnown ? objectCount(task.folderCount, task.fileCount)
                                             : withCount(tr("%n object(s)", "what is copied; files or folders",
                                                            static_cast<int>(task.fileCount)),
                                                         task.fileCount));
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
    if (waiting) { // its row, in the accent (task 033); "Скасувати" is for it alone
        status.columns = true;
        status.row = row(*waiting);
        status.state = State::Waiting;
        status.progress = std::max(0, percent(*waiting));
        status.active = 1;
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

QString TransferTexts::Result::reason() const
{
    if (reasons.size() == 1)
        return reasons.first();
    if (reasons.isEmpty())
        return {};
    return withCount(tr("%n reason(s)", "the result line: they are listed in “Details”",
                        static_cast<int>(reasons.size())),
                     reasons.size());
}

QString TransferTexts::verdict(const core::TransferTaskInfo &task, bool cancelled, bool done)
{
    switch (task.kind) {
    case core::TransferKind::Copy:
        return cancelled ? tr("Cancelled copying") : done ? tr("Copied") : tr("Not copied");
    case core::TransferKind::Move:
        return cancelled ? tr("Cancelled moving") : done ? tr("Moved") : tr("Not moved");
    case core::TransferKind::Delete:
        return cancelled ? tr("Cancelled deleting") : done ? tr("Deleted") : tr("Not deleted");
    case core::TransferKind::Undo:
        return cancelled ? tr("Stopped undoing") : done ? tr("Undone") : tr("Not undone");
    case core::TransferKind::Redo:
        return cancelled ? tr("Stopped redoing") : done ? tr("Redone") : tr("Not redone");
    }
    return {};
}

QString TransferTexts::route(const core::TransferTaskInfo &task, bool *named)
{
    *named = false;
    if (task.takesStep())
        return stepName(task.step);
    const QString target = core::folderName(task.targetFolder);
    if (isDelete(task)) {
        const bool forGood = task.forGood
                             || (task.group(ResultGroup::DeletedForGood).objects() > 0
                                 && task.group(ResultGroup::Done).objects() == 0);
        return (forGood ? tr("from “%1” for good") : tr("from “%1” to the Trash")).arg(target);
    }
    const auto [from, to] = core::shortFolderNames(sourceFolder(task), task.targetFolder);
    if (!task.items.isEmpty() && task.items.first().beside) { // F5 into the same folder: one name
        if (task.items.size() == 1 && task.publishedNames.size() == 1) {
            *named = true;
            return tr("“%1” as “%2” in “%3”").arg(itemName(task), task.publishedNames.first(), target);
        }
        return tr("in “%1”", "Copied in “Documents” · 12 files · next to the originals").arg(target);
    }
    if (groupsOf(task) == QList{ResultGroup::Separate})
        return task.separateFolders.size() == 1
                   ? tr("from “%1” to the new folder “%2”").arg(from, task.separateFolders.first())
                   : tr("from “%1” to new folders").arg(from);
    return tr("from “%1” to “%2”").arg(from, to);
}

QString TransferTexts::numbers(const core::TransferTaskInfo &task, bool cancelled, bool one)
{
    if (task.state == TransferState::Failed) { // it did not start
        const bool intoItself = task.problem && task.problem->kind == core::TransferProblem::Kind::IntoItself;
        return one || intoItself || task.folderCount + task.fileCount == 0
                   ? QString()
                   : objectCount(task.folderCount, task.fileCount);
    }
    const bool any = task.doneObjects() > 0;
    if (cancelled) {
        if (!any || one)
            return {};
        const QString of = ofAll(task);
        switch (task.kind) {
        case core::TransferKind::Copy:
            return tr("copied %1", "Cancelled copying … · copied 19 of 24").arg(of);
        case core::TransferKind::Move:
            return tr("moved %1", "Cancelled moving … · moved 19 of 24").arg(of);
        case core::TransferKind::Delete:
            return tr("deleted %1", "Cancelled deleting … · deleted 19 of 24").arg(of);
        case core::TransferKind::Undo:
        case core::TransferKind::Redo:
            return tr("done %1", "Stopped undoing … · done 19 of 24").arg(of);
        }
        return {};
    }
    if (one)
        return {};
    if (any && task.doneObjects() < task.totalObjects)
        return ofAll(task);
    if (task.takesStep()) // its name has the count
        return {};
    qint64 files = 0;
    qint64 folders = 0;
    for (const ResultGroup group : groupsOf(task)) {
        files += task.group(group).files;
        folders += task.group(group).folders;
    }
    return files + folders > 0 ? objectCount(folders, files) : QString();
}

TransferTexts::Result TransferTexts::finishedResult(const core::TransferTaskInfo &task)
{
    Result result;
    const bool cancelled = task.state == TransferState::Cancelled;
    const bool any = task.doneObjects() > 0;
    result.accent = !cancelled && task.hasFailed(); // not by the user's will
    result.verdict = verdict(task, cancelled, any && !result.accent);
    result.colon = task.takesStep();
    bool named = false;
    result.places = route(task, &named);
    // One object is named in the line: then the numbers and the reasons do not name it.
    const bool one = task.takesStep() ? !task.step.name.isEmpty() : (isOne(task) || named);
    // A folder copied into itself has the target's name: the line names it once, as the target.
    const bool sameAsTarget =
        (task.group(ResultGroup::IntoItself).objects() > 0
         || (task.problem && task.problem->kind == core::TransferProblem::Kind::IntoItself))
        && itemName(task) == core::folderName(task.targetFolder);
    if (one && !named && !task.takesStep() && !sameAsTarget)
        result.places = tr("“%1” %2", "the one object, then from where to where").arg(itemName(task), result.places);
    result.numbers = numbers(task, cancelled, one);
    if (!cancelled) // the user stopped it: that is what happened; the rest is in "Подробиці"
        result.reasons = reasons(task, one);
    return result;
}

QStringList TransferTexts::failureReasons(const core::TransferTaskInfo &task, bool named)
{
    if (task.failures.size() == 1) {
        // The line names it already, unless it is a file inside the named folder.
        const core::TransferFailure &failure = task.failures.first();
        const QString name = task.takesStep() ? task.step.name : itemName(task);
        return {named && core::folderName(failure.object()) == name ? shortReason(failure) : failureSentence(failure)};
    }
    QStringList texts; // in the order they came, each once
    for (const core::TransferFailure &failure : task.failures) {
        const QString text = shortReason(failure);
        if (!texts.contains(text))
            texts << text;
    }
    return texts;
}

QString TransferTexts::reason(const core::TransferTaskInfo &task, ResultGroup group, bool alone)
{
    const bool one = task.group(group).objects() == 1;
    const QString number = count(task.group(group).objects());
    switch (group) {
    case ResultGroup::Done:
    case ResultGroup::Separate:
    case ResultGroup::DeletedForGood:
        return {};
    case ResultGroup::SameRemoved:
        if (isOne(task))
            return tr("the same file was already there, the extra copy is removed");
        return one ? tr("1 was already there, the extra copy is removed")
                   : tr("%1 were already there, the extra copies are removed").arg(number);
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
            .arg(number, old);
    }
    case ResultGroup::Numbered:
        if (isOne(task) && task.numberedNames.size() == 1)
            return tr("as “%1”", "Copied “a.pdf” from … to … · as “a (2).pdf”").arg(task.numberedNames.first());
        if (!task.items.isEmpty() && task.items.first().beside)
            return tr("next to the originals, as “name (2)”");
        return one && task.numberedNames.size() == 1 ? tr("1 as “%1”").arg(task.numberedNames.first())
                                                     : tr("%1 as “name (2)”").arg(number);
    case ResultGroup::KeptExisting:
        return tr("%1 you skipped", "a count").arg(number);
    case ResultGroup::ExistingNewer:
        return one ? tr("1 is newer there") : tr("%1 are newer there").arg(number);
    case ResultGroup::AlreadyThere:
        return tr("%1 skipped: the same are already there").arg(number);
    case ResultGroup::SamePlace:
        return one ? tr("1 is already in this place") : tr("%1 are already in this place").arg(number);
    case ResultGroup::NotRegular:
        return one ? tr("1 is not a regular file") : tr("%1 are not regular files").arg(number);
    case ResultGroup::IntoItself: {
        const QStringList &paths = task.group(group).paths;
        if (one)
            return intoItself(task, paths.size() == 1 ? core::folderName(paths.first()) : itemName(task));
        return isCopy(task) ? tr("%1 folders cannot be copied into themselves").arg(number)
                            : tr("%1 folders cannot be moved into themselves").arg(number);
    }
    case ResultGroup::Cancelled:
        return youCancelled();
    case ResultGroup::Failed:
        return {}; // failureReasons()
    }
    return {};
}

QStringList TransferTexts::reasons(const core::TransferTaskInfo &task, bool one)
{
    if (task.state == TransferState::Failed) // it did not start
        return {problem(task)};
    QStringList texts;
    if (isDelete(task)) {
        const core::ResultGroupInfo &tooLarge = task.group(ResultGroup::DeletedForGood);
        if (task.group(ResultGroup::Done).objects() > 0 && tooLarge.objects() > 0)
            texts << alsoForGood(tooLarge);
        if (task.group(ResultGroup::Cancelled).objects() > 0)
            texts << youCancelled();
        if (!task.failures.isEmpty())
            texts << failureReasons(task, one);
        return texts;
    }
    if (task.takesStep())
        return task.failures.isEmpty() ? texts : failureReasons(task, one);
    // As in the mockup: what was done in another way, what was there, what was left.
    static constexpr ResultGroup kOrder[] = {
        ResultGroup::SameRemoved,          ResultGroup::ReplacedToTrash,      ResultGroup::ReplacedDeleted,
        ResultGroup::ReplacedOlderToTrash, ResultGroup::ReplacedOlderDeleted, ResultGroup::Numbered,
        ResultGroup::AlreadyThere,         ResultGroup::SamePlace,            ResultGroup::KeptExisting,
        ResultGroup::ExistingNewer,        ResultGroup::NotRegular,           ResultGroup::IntoItself,
        ResultGroup::Cancelled,            ResultGroup::Failed,
    };
    QList<ResultGroup> found;
    for (const ResultGroup group : kOrder) {
        if (task.group(group).objects() > 0)
            found << group;
    }
    // Nothing was done for one reason: the numbers count them, the reason says only why.
    const bool only = task.doneObjects() == 0 && found.size() == 1;
    for (const ResultGroup group : std::as_const(found)) {
        if (group == ResultGroup::Failed)
            texts << failureReasons(task, one);
        else
            texts << (only ? onlyReason(task, group) : reason(task, group, found.size() == 1));
    }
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
    case ResultGroup::AlreadyThere:
        return isOne(task) ? tr("already there, exactly the same")
                           : tr("everything is already there, exactly the same");
    case ResultGroup::SamePlace:
        return sameFolder();
    case ResultGroup::NotRegular:
        return one ? tr("not a regular file") : tr("not regular files");
    default:
        return reason(task, group, true);
    }
}

TransferTexts::Line TransferTexts::resultLine(const core::TransferTaskInfo &task)
{
    const Result result = finishedResult(task);
    QString head = result.verdict;
    if (!result.places.isEmpty())
        head += (result.colon ? QStringLiteral(": ") : QStringLiteral(" ")) + result.places;
    QString rest;
    if (!result.numbers.isEmpty())
        rest += dot() + result.numbers;
    if (const QString why = result.reason(); !why.isEmpty())
        rest += dot() + why;
    if (result.accent)
        return {head, rest};
    return {{}, head + rest};
}

QString TransferTexts::cancelledCopying()
{
    return tr("Cancelled copying");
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
    if (task.failures.size() > 1)
        return true;
    if (isOne(task))
        return false;
    QList<ResultGroup> groups = groupsOf(task);
    groups.removeAll(ResultGroup::Done);
    groups.removeAll(ResultGroup::Separate);
    if (task.doneObjects() == 0) // only cancelled: the line says it
        groups.removeAll(ResultGroup::Cancelled);
    return !groups.isEmpty();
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

QString TransferTexts::intoItself(const core::TransferTaskInfo &task, const QString &name)
{
    // The line names the target already: a folder copied into itself has that name (task 033).
    if (name == core::folderName(task.targetFolder))
        return isCopy(task) ? tr("the folder cannot be copied into itself") : tr("the folder cannot be moved into itself");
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

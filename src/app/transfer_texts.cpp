#include "transfer_texts.h"

#include <QDir>
#include <QFileInfo>

#include "duo/core/transfers/transfer_names.h"
#include <QLocale>

namespace duo::app {

using core::TransferState;

QString TransferTexts::size(qint64 bytes)
{
    const QLocale locale = QLocale::system();
    if (bytes < 1024)
        return tr("%1 B").arg(bytes);
    return locale.formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString TransferTexts::speed(double bytesPerSecond)
{
    return tr("%1/s").arg(size(static_cast<qint64>(bytesPerSecond)));
}

QString TransferTexts::duration(qint64 seconds)
{
    if (seconds < 60)
        return tr("%n s left", nullptr, static_cast<int>(std::max<qint64>(seconds, 1)));
    if (seconds < 3600)
        return tr("%n min left", nullptr, static_cast<int>((seconds + 30) / 60));
    return tr("%1 h %2 min left").arg(seconds / 3600).arg((seconds % 3600) / 60);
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

namespace {

// What "done" and "cancelled" count: files; in a move on one volume objects, where a renamed
// folder is one object (020-fix-11 counts it apart, as a folder).
qint64 copiedObjects(const core::TransferTaskInfo &task)
{
    return task.copiedFiles + (task.countsObjects ? task.copiedFolders : 0);
}

} // namespace

TransferTexts::Unit TransferTexts::unit(const core::TransferTaskInfo &task, qint64 count)
{
    // While counting, and in a move on one volume, the number is of the objects chosen (or
    // the objects inside a merged folder): files and folders alike.
    if (!task.counting && !task.countsObjects)
        return Unit::Files;
    if (count == 1 && task.items.size() == 1)
        return task.singleFolder ? Unit::Folder : Unit::Files;
    return Unit::Objects;
}

QString TransferTexts::title(const core::TransferTaskInfo &task)
{
    const int count = static_cast<int>(task.counting || task.totalFiles == 0 ? task.items.size()
                                                                              : task.totalFiles);
    const bool copy = task.kind == core::TransferKind::Copy;
    QString what;
    switch (unit(task, count)) {
    case Unit::Files:
        what = copy ? tr("Copying · %n file(s)", nullptr, count)
                    : tr("Moving · %n file(s)", nullptr, count);
        break;
    case Unit::Objects:
        what = copy ? tr("Copying · %n object(s)", nullptr, count)
                    : tr("Moving · %n object(s)", nullptr, count);
        break;
    case Unit::Folder:
        what = copy ? tr("Copying · %n folder(s)", nullptr, count)
                    : tr("Moving · %n folder(s)", nullptr, count);
        break;
    }
    return tr("%1 → %2").arg(what, QDir::toNativeSeparators(task.targetFolder));
}

QString TransferTexts::summary(const core::TransferTaskInfo &task)
{
    if (task.question)
        return tr("Decision needed");
    QString text = title(task);
    switch (task.state) {
    case TransferState::Queued:
        return text + tr(" · queued");
    case TransferState::Paused:
        return text + tr(" · paused");
    case TransferState::Failed:
        return task.problem ? result(task) : text;
    case TransferState::Done:
        return failedCount(task);
    default:
        break;
    }
    if (task.counting)
        return text + tr(" · counting…");
    text += tr(" · %1%").arg(percent(task));
    if (task.bytesPerSecond > 0)
        text += QStringLiteral(" · ") + speed(task.bytesPerSecond);
    return text;
}

QString TransferTexts::progress(const core::TransferTaskInfo &task)
{
    const int total = static_cast<int>(task.totalFiles);
    const Unit counted = unit(task, total);
    switch (task.state) {
    case TransferState::Queued:
        return tr("Queued");
    case TransferState::Failed:
        return result(task);
    case TransferState::Done:
    {
        const int copied = static_cast<int>(copiedObjects(task));
        switch (unit(task, copied)) {
        case Unit::Files:
            return tr("Done: %n file(s)", nullptr, copied);
        case Unit::Objects:
            return tr("Done: %n object(s)", nullptr, copied);
        case Unit::Folder:
            return tr("Done: %n folder(s)", nullptr, copied);
        }
        return {};
    }
    case TransferState::Cancelled:
        switch (counted) {
        case Unit::Files:
            return tr("Cancelled: %1 of %n file(s)", nullptr, total).arg(copiedObjects(task));
        case Unit::Objects:
            return tr("Cancelled: %1 of %n object(s)", nullptr, total).arg(copiedObjects(task));
        case Unit::Folder:
            return tr("Cancelled: %1 of %n folder(s)", nullptr, total).arg(copiedObjects(task));
        }
        return {};
    default:
        break;
    }
    if (task.counting)
        return tr("Counting…");
    QString text;
    switch (counted) {
    case Unit::Files:
        text = tr("%1 of %n file(s)", nullptr, total).arg(task.doneFiles);
        break;
    case Unit::Objects:
        text = tr("%1 of %n object(s)", nullptr, total).arg(task.doneFiles);
        break;
    case Unit::Folder:
        text = tr("%1 of %n folder(s)", nullptr, total).arg(task.doneFiles);
        break;
    }
    if (task.totalBytes > 0)
        text += tr(" · %1 of %2").arg(size(task.doneBytes), size(task.totalBytes));
    if (task.state == TransferState::Paused)
        return text + tr(" · paused");
    if (task.bytesPerSecond > 0)
        text += QStringLiteral(" · ") + speed(task.bytesPerSecond);
    if (task.secondsLeft)
        text += QStringLiteral(" · ") + duration(*task.secondsLeft);
    return text;
}

QString TransferTexts::headline(const core::TransferTaskInfo &task)
{
    using core::TransferState;
    const bool copy = task.kind == core::TransferKind::Copy;
    const int total = static_cast<int>(task.totalFiles);
    const Unit counted = unit(task, total);
    switch (task.state) {
    case TransferState::Failed:
        return result(task); // "Не скопійовано: не вистачає місця (…)"
    case TransferState::Cancelled:
        return progress(task); // "Скасовано: 3 з 22 файлів"
    case TransferState::Done:
        return result(task); // "Скопійовано 137 з 250"
    case TransferState::Queued:
        return copy ? tr("Copying · queued") : tr("Moving · queued");
    default:
        break;
    }
    if (task.counting)
        return copy ? tr("Copying · counting…") : tr("Moving · counting…");
    const qint64 done = task.doneFiles;
    switch (counted) {
    case Unit::Files:
        return copy ? tr("Copying · %1 of %n file(s)", nullptr, total).arg(done)
                    : tr("Moving · %1 of %n file(s)", nullptr, total).arg(done);
    case Unit::Objects:
        return copy ? tr("Copying · %1 of %n object(s)", nullptr, total).arg(done)
                    : tr("Moving · %1 of %n object(s)", nullptr, total).arg(done);
    case Unit::Folder:
        return copy ? tr("Copying · %1 of %n folder(s)", nullptr, total).arg(done)
                    : tr("Moving · %1 of %n folder(s)", nullptr, total).arg(done);
    }
    return {};
}

namespace {

QString sourceFolder(const core::TransferTaskInfo &task)
{
    return task.items.isEmpty() ? QString() : QFileInfo(task.items.first().source).absolutePath();
}

} // namespace

QString TransferTexts::route(const core::TransferTaskInfo &task)
{
    const QString from = sourceFolder(task);
    if (from.isEmpty())
        return core::shortFolderNames(task.targetFolder, task.targetFolder).second;
    const auto [shortFrom, shortTo] = core::shortFolderNames(from, task.targetFolder);
    return tr("%1 → %2").arg(shortFrom, shortTo);
}

QString TransferTexts::routeToolTip(const core::TransferTaskInfo &task)
{
    QString text = tr("%1 → %2").arg(QDir::toNativeSeparators(sourceFolder(task)),
                                      QDir::toNativeSeparators(task.targetFolder));
    if ((task.state == TransferState::Running || task.state == TransferState::Paused)
        && !task.currentFile.isEmpty())
        text += QLatin1Char('\n') + QDir::toNativeSeparators(task.currentFile);
    return text;
}

QString TransferTexts::details(const core::TransferTaskInfo &task)
{
    if (!core::isActiveTransferState(task.state) || task.counting
        || task.state == TransferState::Queued)
        return {};
    QStringList parts;
    if (task.totalBytes > 0)
        parts << tr("%1 of %2").arg(size(task.doneBytes), size(task.totalBytes));
    if (task.state == TransferState::Paused) {
        parts << tr("paused");
    } else if (task.state == TransferState::Running) {
        if (task.bytesPerSecond > 0)
            parts << speed(task.bytesPerSecond);
        if (task.secondsLeft)
            parts << duration(*task.secondsLeft);
    }
    return parts.join(QStringLiteral(" · "));
}

QString TransferTexts::result(const core::TransferTaskInfo &task)
{
    const bool copy = task.kind == core::TransferKind::Copy;
    if (task.state == TransferState::Failed) // it did not start: the reason
        return task.problem ? (copy ? tr("Not copied: %1") : tr("Not moved: %1")).arg(problem(*task.problem))
                            : QString();
    // Counted in objects: files, and an empty folder as one (design section 7). Never "0".
    const qint64 done = task.doneObjects();
    const qint64 total = task.totalObjects;
    if (done == 0)
        return copy ? tr("Nothing copied") : tr("Nothing moved");
    const bool all = done >= total;
    const bool onlyDone = done == task.group(core::ResultGroup::Done).objects();
    if (all && onlyDone && task.separateFolders.size() == 1) // "Окремою папкою"
        return (copy ? tr("Copied %1 to “%2”") : tr("Moved %1 to “%2”"))
            .arg(QLocale::system().toString(done), task.separateFolders.first());
    if (all)
        return (copy ? tr("Copied %1") : tr("Moved %1")).arg(QLocale::system().toString(done));
    return (copy ? tr("Copied %1 of %2") : tr("Moved %1 of %2"))
        .arg(QLocale::system().toString(done), QLocale::system().toString(total));
}

bool TransferTexts::hasDetails(const core::TransferTaskInfo &task)
{
    if (task.state != TransferState::Done && task.state != TransferState::Cancelled)
        return false;
    const qint64 done = task.doneObjects();
    return done < task.totalObjects || done == 0 || !task.failures.isEmpty()
           || task.group(core::ResultGroup::ReplacedToTrash).objects() > 0
           || task.group(core::ResultGroup::ReplacedDeleted).objects() > 0
           || task.group(core::ResultGroup::Numbered).objects() > 0;
}

QString TransferTexts::resultLine(const core::TransferTaskInfo &task)
{
    const QString line = result(task);
    return hasDetails(task) ? line + QStringLiteral(" · ") + detailsLink() : line;
}

QString TransferTexts::detailsLink()
{
    return tr("Details", "the result line: the reasons behind it");
}

QString TransferTexts::groupTitle(core::TransferKind kind, core::ResultGroup group)
{
    const bool copy = kind == core::TransferKind::Copy;
    using core::ResultGroup;
    switch (group) {
    case ResultGroup::Done:
        return copy ? tr("Copied", "a group of Details") : tr("Moved", "a group of Details");
    case ResultGroup::ReplacedToTrash:
        return tr("Replaced (the old ones are in the Trash)");
    case ResultGroup::ReplacedDeleted:
        return tr("Replaced (the old ones are deleted for good)");
    case ResultGroup::Numbered:
        return tr("Saved as “(2)”");
    case ResultGroup::AlreadyThere:
        return tr("Already there");
    case ResultGroup::SamePlace:
        return tr("Already in this place");
    case ResultGroup::KeptExisting:
        return copy ? tr("You kept the existing ones")
                    : tr("You kept the existing ones (these stay in the source)");
    case ResultGroup::ExistingNewer:
        return tr("The existing ones are newer");
    case ResultGroup::NotRegular:
        return tr("Skipped: not a regular file");
    case ResultGroup::Cancelled:
        return tr("Cancelled", "a group of Details");
    case ResultGroup::Failed:
        return tr("Failed", "a group of Details");
    }
    return {};
}

QString TransferTexts::objectCount(qint64 files, qint64 folders)
{
    const QString f = tr("%n file(s)", "a count in Details", static_cast<int>(files));
    const QString d = tr("%n folder(s)", "a count in Details", static_cast<int>(folders));
    if (files > 0 && folders > 0)
        return tr("%1 and %2", "files and folders").arg(f, d);
    return folders > 0 ? d : f;
}

QString TransferTexts::failedCount(const core::TransferTaskInfo &task)
{
    const int count = static_cast<int>(task.failures.size());
    if (count == 0)
        return tr("Done");
    // A failure in a move on one volume can be a whole folder.
    if (task.countsObjects)
        return tr("Failed: %n object(s)", nullptr, count);
    return tr("Failed: %n file(s)", nullptr, count);
}

QString TransferTexts::problem(const core::TransferProblem &problem)
{
    switch (problem.kind) {
    case core::TransferProblem::Kind::NotEnoughSpace:
        return tr("not enough space (%1 needed, %2 free)")
            .arg(size(problem.neededBytes), size(problem.availableBytes));
    case core::TransferProblem::Kind::IntoItself:
        return tr("a folder cannot go into itself (%1)").arg(QDir::toNativeSeparators(problem.path));
    case core::TransferProblem::Kind::TargetMissing:
        return tr("the target folder is gone (%1)").arg(QDir::toNativeSeparators(problem.path));
    }
    return {};
}

// ---------------------------------------------------------------- the question card

TransferTexts::ConflictSummary TransferTexts::summarize(const core::TransferQuestion &question,
                                                        int folder)
{
    ConflictSummary summary;
    summary.trash = question.trash;
    summary.allMerged = true;
    for (qsizetype i = 0; i < question.folders.size(); ++i) {
        if (folder >= 0 && i != folder)
            continue;
        const core::ConflictFolder &f = question.folders[i];
        ++summary.folders;
        summary.different += f.fileCount;
        summary.same += f.sameFiles;
        summary.fresh += f.newFiles;
        summary.existingFiles += f.existingFiles;
        summary.incomingFiles += f.incomingFiles;
        summary.existingNewer += f.existingNewer;
        summary.allMerged = summary.allMerged && f.merged();
        summary.separateName = f.separateName;
    }
    if (summary.folders != 1)
        summary.separateName.clear();
    return summary;
}

QList<core::ConflictOutcome> TransferTexts::outcomes(const ConflictSummary &summary)
{
    using core::ConflictOutcome;
    if (looksUpdated(summary))
        return {ConflictOutcome::Newer, ConflictOutcome::Existing, ConflictOutcome::Both};
    QList<ConflictOutcome> list;
    if (summary.allMerged)
        list << ConflictOutcome::Separate;
    list << ConflictOutcome::Incoming << ConflictOutcome::Existing << ConflictOutcome::Both;
    return list;
}

QString TransferTexts::outcomeButton(const ConflictSummary &summary, core::ConflictOutcome outcome)
{
    using core::ConflictOutcome;
    const QString n = QLocale::system().toString(summary.different);
    switch (outcome) {
    case ConflictOutcome::Separate:
        return tr("Separate folder");
    case ConflictOutcome::Incoming:
        return tr("Replace %1").arg(n);
    case ConflictOutcome::Existing:
        return looksUpdated(summary) ? tr("Keep the existing ones") : tr("Keep the existing %1").arg(n);
    case ConflictOutcome::Newer:
        return tr("Update to the newer ones");
    case ConflictOutcome::Both:
        return tr("Keep both", "many files");
    case ConflictOutcome::PerFile:
        break;
    }
    return {};
}

QString TransferTexts::forGood()
{
    return tr("for good", "deleted for good: no Trash on that disk");
}

QString TransferTexts::outcomeText(const ConflictSummary &summary, core::ConflictOutcome outcome)
{
    using core::ConflictOutcome;
    const int different = static_cast<int>(summary.different);
    const int fresh = static_cast<int>(summary.fresh);
    // The old versions go to the Trash, or are deleted for good where there is none (3.7).
    const auto gone = [&summary](int count, bool older) {
        if (!summary.trash)
            return older ? tr("%n older version(s) will be deleted %1", nullptr, count).arg(forGood())
                         : tr("%n existing will be deleted %1", nullptr, count).arg(forGood());
        return older ? tr("%n older version(s) go to the Trash", nullptr, count)
                     : tr("%n existing go to the Trash", nullptr, count);
    };
    switch (outcome) {
    case ConflictOutcome::Separate:
        return tr("the new ones go to “%1”, the existing folder does not change")
            .arg(summary.separateName);
    case ConflictOutcome::Incoming:
        return gone(different, false) + QStringLiteral(", ")
               + tr("the folder will have %n new", nullptr, different + fresh);
    case ConflictOutcome::Newer: {
        const int replaced = static_cast<int>(summary.different - summary.existingNewer);
        const int newer = static_cast<int>(summary.existingNewer);
        QStringList parts;
        if (replaced > 0)
            parts << gone(replaced, true);
        if (newer > 0)
            parts << tr("%n existing are newer and stay", nullptr, newer);
        return parts.join(QStringLiteral(", "));
    }
    case ConflictOutcome::Existing: {
        QString text = tr("%n existing stay", nullptr, different);
        if (fresh > 0)
            text += QStringLiteral(", ") + tr("%n new are added", nullptr, fresh);
        return text;
    }
    case ConflictOutcome::Both: {
        QString text = tr("%n new are saved as “name (2)”", nullptr, different);
        if (!looksUpdated(summary) && summary.existingFiles > 0)
            text += QStringLiteral(", ")
                    + tr("%n in all", "files in the folder", static_cast<int>(summary.existingFiles + summary.incomingFiles));
        return text;
    }
    case ConflictOutcome::PerFile:
        break;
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
    case TransferErrorKind::CannotMoveToTrash:
        return tr("The existing file could not go to the Trash, so it was kept");
    }
    return {};
}


} // namespace duo::app

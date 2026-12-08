#include "transfer_texts.h"

#include <QDir>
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
    if (task.state == TransferState::DecisionNeeded)
        return tr("Decision needed");
    QString text = title(task);
    switch (task.state) {
    case TransferState::Queued:
        return text + tr(" · queued");
    case TransferState::Paused:
        return text + tr(" · paused");
    case TransferState::Failed:
        return task.problem ? problem(*task.problem) : text;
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
        return task.problem ? problem(*task.problem) : QString();
    case TransferState::Done:
    {
        const int copied = static_cast<int>(task.copiedFiles);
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
            return tr("Cancelled: %1 of %n file(s)", nullptr, total).arg(task.copiedFiles);
        case Unit::Objects:
            return tr("Cancelled: %1 of %n object(s)", nullptr, total).arg(task.copiedFiles);
        case Unit::Folder:
            return tr("Cancelled: %1 of %n folder(s)", nullptr, total).arg(task.copiedFiles);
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

QString TransferTexts::result(const core::TransferTaskInfo &task)
{
    const bool copy = task.kind == core::TransferKind::Copy;
    const int copied = static_cast<int>(task.copiedFiles);
    const int skipped = static_cast<int>(std::max<qint64>(0, task.doneFiles - task.copiedFiles));
    if (copied == 0) {
        switch (unit(task, skipped)) {
        case Unit::Files:
            return tr("Skipped: %n file(s)", nullptr, skipped);
        case Unit::Objects:
            return tr("Skipped: %n object(s)", nullptr, skipped);
        case Unit::Folder:
            return tr("Skipped: %n folder(s)", nullptr, skipped);
        }
        return {};
    }
    QString text;
    switch (unit(task, copied)) {
    case Unit::Files:
        text = copy ? tr("Copied: %n file(s)", nullptr, copied) : tr("Moved: %n file(s)", nullptr, copied);
        break;
    case Unit::Objects:
        text = copy ? tr("Copied: %n object(s)", nullptr, copied)
                    : tr("Moved: %n object(s)", nullptr, copied);
        break;
    case Unit::Folder:
        text = copy ? tr("Copied: %n folder(s)", nullptr, copied)
                    : tr("Moved: %n folder(s)", nullptr, copied);
        break;
    }
    if (skipped > 0)
        text += tr(", skipped: %1").arg(skipped);
    return text;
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
        return tr("Not enough space: %1 needed, %2 free")
            .arg(size(problem.neededBytes), size(problem.availableBytes));
    case core::TransferProblem::Kind::IntoItself:
        return tr("A folder cannot go into itself: %1")
            .arg(QDir::toNativeSeparators(problem.path));
    case core::TransferProblem::Kind::TargetMissing:
        return tr("The target folder is gone: %1").arg(QDir::toNativeSeparators(problem.path));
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
    }
    return {};
}

QString TransferTexts::choice(core::ConflictChoice choice)
{
    using core::ConflictChoice;
    switch (choice) {
    case ConflictChoice::Skip:
        return tr("Skip");
    case ConflictChoice::Replace:
        return tr("Replace");
    case ConflictChoice::ReplaceIfNewer:
        return tr("Replace if newer");
    case ConflictChoice::KeepBoth:
        return tr("Keep both");
    case ConflictChoice::OtherName:
        return tr("Other name…");
    case ConflictChoice::Merge:
        return tr("Merge");
    }
    return {};
}

QString TransferTexts::nameProblem(core::NameProblem problem)
{
    using core::NameProblem;
    switch (problem) {
    case NameProblem::None:
        return {};
    case NameProblem::Empty:
        return tr("Type a name");
    case NameProblem::InvalidCharacters:
        return tr("The name has characters that are not allowed");
    case NameProblem::ReservedName:
        return tr("This name is reserved by the system");
    case NameProblem::TooLong:
        return tr("The name is too long");
    case NameProblem::Exists:
        return tr("This name is already taken");
    }
    return {};
}

} // namespace duo::app

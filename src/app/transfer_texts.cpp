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
        return task.problem ? problem(*task.problem) : QString();
    case TransferState::Cancelled:
        return progress(task); // "Скасовано: 3 з 22 файлів"
    case TransferState::Done:
        return result(task); // "Скопійовано 21 · 300 вже були"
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
    // Only the parts that apply (design section 7): "Скопійовано 12 файлів і 2 папки · 300 вже
    // були". Never "0" (020-fix-11).
    const bool copy = task.kind == core::TransferKind::Copy;
    QStringList parts;
    QStringList what;
    if (task.copiedFiles > 0)
        what << tr("%n file(s)", "copied or moved: the result line", static_cast<int>(task.copiedFiles));
    if (task.copiedFolders > 0)
        what << tr("%n folder(s)", "copied or moved: the result line", static_cast<int>(task.copiedFolders));
    if (!what.isEmpty()) {
        const QString done = what.size() == 1 ? what.first()
                                              : tr("%1 and %2", "files and folders").arg(what[0], what[1]);
        parts << (copy ? tr("Copied %1") : tr("Moved %1")).arg(done);
    }
    if (task.alreadyThere > 0)
        parts << tr("%n already there", nullptr, static_cast<int>(task.alreadyThere));
    if (task.savedAsNumbered > 0)
        parts << tr("%n saved as “(2)”", nullptr, static_cast<int>(task.savedAsNumbered));
    if (task.keptExisting > 0)
        parts << tr("%n not copied: you kept the existing ones", nullptr,
                    static_cast<int>(task.keptExisting));
    if (task.leftInSource > 0)
        parts << tr("%n left in the source (you kept the existing ones)", nullptr,
                    static_cast<int>(task.leftInSource));
    if (task.sameObject > 0) // the source and the target are one object (020-fix-9)
        parts << tr("%n — the same file(s), nothing changed", nullptr, static_cast<int>(task.sameObject));
    if (parts.isEmpty()) // nothing went: the failures say why, or nothing changed at all
        return task.failures.isEmpty() ? tr("Nothing changed") : failedCount(task);
    return parts.join(QStringLiteral(" · "));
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
    case TransferErrorKind::CannotRemoveMovedFolder:
        return tr("Moved, but the source folder could not be removed");
    case TransferErrorKind::CannotRemoveMovedFile:
        return tr("Moved, but the source file could not be removed");
    case TransferErrorKind::TooLargeForFat32:
        return tr("The file is larger than 4 GB: a FAT32 disk cannot hold it");
    }
    return {};
}


} // namespace duo::app

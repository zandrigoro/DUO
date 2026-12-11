#include "file_action_texts.h"

#include <QFileInfo>

#include <algorithm>

#include "duo/core/list/file_list_model.h"
#include "duo/core/transfers/transfer_names.h"
#include "transfer_texts.h"

namespace duo::app {

using core::NameProblem;
using core::platform::SystemErrorCause;

QString FileActionTexts::deleteQuestion(const core::DeleteRequest &request)
{
    QString what = TransferTexts::filesAndFolders(request.files, request.folders);
    if (request.paths.size() == 1) { // one object: by its name
        const QString name = QFileInfo(request.paths.first()).fileName().toHtmlEscaped();
        what = (request.folders > 0 ? tr("The folder “%1”", "… will be deleted for good")
                                    : tr("The file “%1”", "… will be deleted for good"))
                   .arg(name);
    }
    if (request.tooLarge || request.tooLong) {
        if (request.paths.size() > 1)
            what = TransferTexts::objectCount(request.folders, request.files);
        const bool one = request.paths.size() == 1;
        QString question;
        if (!request.tooLong)
            question = one ? tr("%1 does not fit in the Trash and will be <b>deleted for good</b>.", "one file or folder")
                           : tr("%1 do not fit in the Trash and will be <b>deleted for good</b>.",
                                "several files or folders");
        else if (!request.tooLarge)
            question = one ? tr("%1 has too long a path for the Trash and will be <b>deleted for good</b>.",
                                "one file or folder")
                           : tr("%1 have too long a path for the Trash and will be <b>deleted for good</b>.",
                                "several files or folders");
        else
            question = tr("%1 do not fit in the Trash or have too long a path for it and will be "
                          "<b>deleted for good</b>.",
                          "several files or folders");
        question = question.arg(what);
        return request.hasRest ? question + QLatin1Char(' ') + tr("The rest will go to the Trash.") : question;
    }
    const QString sentence = tr("%1 will be <b>deleted for good</b>.").arg(what);
    if (request.withShift)
        return sentence + QLatin1Char(' ') + tr("This cannot be undone.");
    const QString drive = core::driveName(request.paths.value(0));
    return (drive.isEmpty() ? tr("This disk has no Trash.") : tr("“%1” has no Trash.").arg(drive))
           + QLatin1Char(' ') + sentence;
}

QString FileActionTexts::nameProblem(const core::NameCheck &check)
{
    switch (check.problem) {
    case NameProblem::None:
        return {};
    case NameProblem::Empty:
        return tr("A name cannot be empty");
    case NameProblem::BadCharacter:
        if (!check.character.isPrint())
            return tr("This character cannot be used in a name on this disk");
        return tr("The character “%1” cannot be used in a name on this disk").arg(check.character);
    case NameProblem::Reserved:
        return tr("The system keeps this name for itself");
    case NameProblem::EndsWithDotOrSpace:
        return tr("A name cannot end with a dot or a space on this disk");
    case NameProblem::TooLong:
        return tr("The name is too long");
    case NameProblem::Taken:
        return tr("That name is already used in this folder");
    case NameProblem::PathSeparator:
        return tr("A file name cannot contain “/” or “\\”: folders are not created here");
    }
    return {};
}

QString FileActionTexts::newItemName(FileAction action)
{
    if (action == FileAction::NewFile) // ".txt" stays visible: the user may change it to any extension
        return tr("New file", "the first name of a new file, before its extension .txt") + QStringLiteral(".txt");
    return tr("New folder", "the name of a folder just created");
}

QString FileActionTexts::renamed(const QString &from, const QString &to)
{
    return tr("Renamed “%1” to “%2”").arg(from, to);
}

QString FileActionTexts::notRenamed(const QString &name, const QString &reason)
{
    // The reasons of the name box are sentences of their own ("That name is …"): here they follow a colon.
    QString why = reason;
    if (!why.isEmpty())
        why[0] = why.at(0).toLower();
    return tr("Could not rename “%1”: %2").arg(name, why);
}

QString FileActionTexts::created(const QString &name, bool isFolder)
{
    return (isFolder ? tr("Created the folder “%1”") : tr("Created the file “%1”")).arg(name);
}

QString FileActionTexts::createdHidden(const QString &name)
{
    return tr("Created the file “%1”: it is hidden").arg(name);
}

QString FileActionTexts::alreadyExists(const QString &name)
{
    return tr("“%1” already exists in this folder").arg(name);
}

QString FileActionTexts::notCreated(const QString &reason, bool isFolder)
{
    return (isFolder ? tr("Could not create the folder: %1") : tr("Could not create the file: %1")).arg(reason);
}

QString FileActionTexts::createReason(const QString &folder, const core::FileActionResult &result)
{
    if (result.folderMissing)
        return tr("the folder “%1” no longer exists").arg(core::folderName(folder));
    if (result.cause == SystemErrorCause::NoAccess)
        return tr("no access to “%1”").arg(core::folderName(folder));
    if (result.cause == SystemErrorCause::DiskFull)
        return tr("the disk is full");
    return result.detail.trimmed();
}

QString FileActionTexts::noFolderReason(core::PaneList::Status status)
{
    switch (status) {
    case core::PaneList::Status::Reading:
        return tr("the folder is still being read");
    case core::PaneList::Status::Stopped:
        return tr("the reading of the folder was stopped");
    case core::PaneList::Status::Unavailable:
        return tr("the folder in the pane is unavailable");
    case core::PaneList::Status::NoFolder:
    case core::PaneList::Status::Ready:
        break;
    }
    return tr("no folder is open in the pane");
}

QString FileActionTexts::renameReason(const QString &name, const core::FileActionResult &result)
{
    if (!result.check.ok())
        return nameProblem(result.check);
    Q_UNUSED(name); // the line names it already
    if (result.cause == SystemErrorCause::InUse)
        return tr("it is open in another program");
    if (result.cause == SystemErrorCause::NoAccess)
        return tr("no access to it");
    return result.detail.trimmed();
}

QString FileActionTexts::copiedAs(core::CopyAs as, qsizetype count, const QString &text)
{
    const int n = static_cast<int>(count);
    if (count == 1)
        return (as == core::CopyAs::Name ? tr("Copied the name “%1”") : tr("Copied the path “%1”")).arg(text);
    return TransferTexts::withCount(as == core::CopyAs::Name ? tr("Copied %n name(s)", nullptr, n)
                                                             : tr("Copied %n path(s)", nullptr, n),
                                    count);
}

QString FileActionTexts::noFilesToPaste()
{
    return tr("There are no files on the clipboard");
}

QString FileActionTexts::alreadyInFolder()
{
    return tr("the files are already in this folder");
}

QString FileActionTexts::clipboardRefused()
{
    return tr("Could not copy: another program is using the clipboard, try again");
}

QString FileActionTexts::dropHint(core::DropEffect effect, const QString &folder)
{
    switch (effect) {
    case core::DropEffect::None:
        break;
    case core::DropEffect::Copy:
        return folder.isEmpty() ? tr("Copy", "what a drop does") : tr("Copy to “%1”", "what a drop does").arg(folder);
    case core::DropEffect::Move:
        return folder.isEmpty() ? tr("Move", "what a drop does") : tr("Move to “%1”", "what a drop does").arg(folder);
    }
    return {};
}

QString FileActionTexts::openReason(const QString &path, const core::platform::OpenResult &result)
{
    using core::platform::OpenStatus;
    switch (result.status) {
    case OpenStatus::Opened:
        return {};
    case OpenStatus::NoProgram: {
        const QString extension = core::splitFileName(QFileInfo(path).fileName(), false).ext;
        return extension.isEmpty() ? tr("no program opens files without an extension")
                                   : tr("no program opens .%1 files").arg(extension);
    }
    case OpenStatus::Missing:
        return tr("the file is no longer there");
    case OpenStatus::NoAccess:
        return tr("no access to the file");
    case OpenStatus::Cancelled:
        return TransferTexts::youCancelled();
    case OpenStatus::Failed:
        break;
    }
    return result.detail.isEmpty() ? tr("the system did not say why") : result.detail.simplified();
}

QList<FileActionTexts::NotOpenedGroup> FileActionTexts::notOpenedGroups(const core::OpenReport &report)
{
    QList<NotOpenedGroup> groups;
    for (const core::OpenReport::Failure &failure : report.failures) {
        const QString reason = openReason(failure.path, failure.result);
        auto group = std::find_if(groups.begin(), groups.end(),
                                  [&reason](const NotOpenedGroup &g) { return g.reason == reason; });
        if (group == groups.end())
            group = groups.insert(groups.end(), NotOpenedGroup{reason, {}, 0});
        group->paths << failure.path;
        ++group->count;
    }
    if (report.overLimit())
        groups << NotOpenedGroup{tr("DUO opens at most %1 at once").arg(core::FileOpener::kMaxAtOnce), {},
                                 report.files - core::FileOpener::kMaxAtOnce};
    if (report.folders > 0)
        groups << NotOpenedGroup{tr("folders open one at a time"), {}, report.folders};
    return groups;
}

QString FileActionTexts::notOpened(const core::OpenReport &report)
{
    // One sentence (task 033): one reason after the colon; several are counted.
    QStringList why;
    if (!report.failures.isEmpty()) {
        const core::OpenReport::Failure &first = report.failures.first();
        const QString name = QFileInfo(first.path).fileName();
        const QString reason = openReason(first.path, first.result);
        if (report.files == 1 && report.folders == 0)
            return tr("Could not open “%1”: %2").arg(name, reason);
        if (report.failures.size() == 1)
            why << tr("%1 (“%2”)", "why, then the file it is about").arg(reason, name);
        for (const core::OpenReport::Failure &failure : report.failures) { // each reason once
            const QString text = openReason(failure.path, failure.result);
            if (report.failures.size() > 1 && !why.contains(text))
                why << text;
        }
    }
    if (report.overLimit())
        why << tr("DUO opens at most %1 at once").arg(core::FileOpener::kMaxAtOnce);
    if (report.folders > 0)
        why << tr("folders open one at a time");
    if (why.isEmpty())
        return {};
    const qint64 all = report.files + report.folders;
    const QString opened = TransferTexts::withCount(tr("Opened %n of %1 file(s)", "Opened 10 of 25 files", static_cast<int>(report.opened)),
                                                    report.opened)
                               .arg(TransferTexts::count(all));
    if (why.size() == 1)
        return tr("%1: %2", "Opened 10 of 25 files: DUO opens at most 10 at once").arg(opened, why.first());
    return tr("%1, %2", "Opened 3 of 25 files, for two different reasons").arg(opened, TransferTexts::differentReasons(why.size()));
}

} // namespace duo::app

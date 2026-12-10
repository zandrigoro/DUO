#include "file_action_texts.h"

#include <QFileInfo>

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
        return tr("This name is already taken in this folder");
    }
    return {};
}

QString FileActionTexts::newItemName(FileAction action)
{
    if (action == FileAction::NewTextFile)
        return tr("New text file", "the name of a file just created") + QStringLiteral(".txt");
    if (action == FileAction::NewMarkdownFile)
        return tr("New file", "the name of a file just created") + QStringLiteral(".md");
    if (action == FileAction::NewOtherFile)
        return tr("New file", "the name of a file just created");
    return tr("New folder", "the name of a folder just created");
}

QString FileActionTexts::renamed(const QString &from, const QString &to)
{
    return tr("Renamed: “%1” → “%2”").arg(from, to);
}

QString FileActionTexts::notRenamed(const QString &reason)
{
    return tr("Not renamed: %1").arg(reason);
}

QString FileActionTexts::created(const QString &name, bool isFolder)
{
    return (isFolder ? tr("Folder created: “%1”") : tr("File created: “%1”")).arg(name);
}

QString FileActionTexts::notCreated(const QString &reason, bool isFolder)
{
    return (isFolder ? tr("Folder not created: %1") : tr("File not created: %1")).arg(reason);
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
    if (result.cause == SystemErrorCause::InUse)
        return tr("“%1” is open in another program").arg(name);
    if (result.cause == SystemErrorCause::NoAccess)
        return tr("no access to “%1”").arg(name);
    return result.detail.trimmed();
}

QString FileActionTexts::copiedAs(core::CopyAs as, qsizetype count, const QString &text)
{
    const bool one = count == 1;
    const QString what = one ? text : QString::number(count);
    if (as == core::CopyAs::Name)
        return (one ? tr("Copied the name: %1") : tr("Copied the names: %1", "%1 is how many")).arg(what);
    return (one ? tr("Copied the path: %1") : tr("Copied the paths: %1", "%1 is how many")).arg(what);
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
    return tr("the clipboard is busy, try again");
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
        return extension.isEmpty() ? tr("there is no program for files without an extension")
                                   : tr("there is no program for .%1 files").arg(extension);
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

QString FileActionTexts::notOpened(const core::OpenReport &report)
{
    QStringList why;
    if (!report.failures.isEmpty()) {
        const core::OpenReport::Failure &first = report.failures.first();
        const QString name = QFileInfo(first.path).fileName();
        const QString reason = openReason(first.path, first.result);
        const int more = static_cast<int>(report.failures.size()) - 1;
        if (report.files == 1 && report.folders == 0)
            return tr("Not opened “%1”: %2").arg(name, reason);
        why << tr("“%1”: %2", "a file that was not opened, and why").arg(name, reason);
        if (more > 0)
            why << tr("%n more not opened", nullptr, more);
    }
    if (report.overLimit())
        why << tr("more than %1 at once are not opened").arg(core::FileOpener::kMaxAtOnce);
    if (report.folders > 0)
        why << tr("folders open one at a time");
    if (why.isEmpty())
        return {};
    return tr("Opened %1 of %2: %3")
        .arg(QString::number(report.opened), QString::number(report.files + report.folders),
             why.join(QStringLiteral(" · ")));
}

} // namespace duo::app

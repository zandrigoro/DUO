#include "file_action_texts.h"

#include <QFileInfo>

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

QString FileActionTexts::newFolderName()
{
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

QString FileActionTexts::folderCreated(const QString &name)
{
    return tr("Folder created: “%1”").arg(name);
}

QString FileActionTexts::folderNotCreated(const QString &folder, const core::FileActionResult &result)
{
    QString reason = result.detail.trimmed();
    if (result.cause == SystemErrorCause::NoAccess)
        reason = tr("no access to “%1”").arg(core::folderName(folder));
    else if (result.cause == SystemErrorCause::DiskFull)
        reason = tr("the disk is full");
    return tr("Folder not created: %1").arg(reason);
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

} // namespace duo::app

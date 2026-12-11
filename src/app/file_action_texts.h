#pragma once

#include <QCoreApplication>
#include <QString>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/list/pane_list.h"
#include "navigation_keys.h"

namespace duo::app {

// The words of delete, rename, new folder (task 022), new file and open (task 027), translated. No widgets here, so the
// tests read the same texts the window shows.
class FileActionTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::FileActionTexts)

public:
    // The question before deleting for good, as rich text (names are escaped).
    static QString deleteQuestion(const core::DeleteRequest &request);
    // The red line under the rename editor; empty for a good name.
    static QString nameProblem(const core::NameCheck &check);

    // The name a new object gets: "Нова папка", "Новий файл.txt" (createsItem()).
    static QString newItemName(FileAction action);

    // The status bar after the actions.
    static QString renamed(const QString &from, const QString &to);
    // "Could not rename “a”: that name is already used in this folder".
    static QString notRenamed(const QString &name, const QString &reason);
    static QString created(const QString &name, bool isFolder);
    // A new file the list does not show (".gitignore" while hidden files are not shown; task 034).
    static QString createdHidden(const QString &name);
    // The red line of the editor of a new file whose typed name is taken (task 034).
    static QString alreadyExists(const QString &name);
    static QString notCreated(const QString &reason, bool isFolder);
    // Why nothing was created in `folder`.
    static QString createReason(const QString &folder, const core::FileActionResult &result);
    // Why nothing can be created in a pane whose list is not ready.
    static QString noFolderReason(core::PaneList::Status status);
    // Why `name` was not renamed: a wrong new name, or what the system said.
    static QString renameReason(const QString &name, const core::FileActionResult &result);

    // The clipboard (task 026).
    // "Скопійовано шлях: C:/…", "Скопійовано шляхи: 3"; `text` is what was copied.
    static QString copiedAs(core::CopyAs as, qsizetype count, const QString &text);
    static QString noFilesToPaste();    // "У буфері обміну немає файлів"
    static QString alreadyInFolder();   // "файли вже в цій папці"
    static QString clipboardRefused();  // another program holds the clipboard

    // At the mouse during a drag (task 031): "Копіювати", "Перемістити в «Фото»". Empty for None.
    static QString dropHint(core::DropEffect effect, const QString &folder);

    // Opening files (task 027): what was not opened and why, in one line. Empty: all were.
    static QString notOpened(const core::OpenReport &report);
    // "Подробиці" of that line (task 035): one group per reason, in the order of the line, with the files it is
    // about (none for the limit and the folders) and how many.
    struct NotOpenedGroup
    {
        QString reason;
        QStringList paths;
        qsizetype count = 0;
    };
    static QList<NotOpenedGroup> notOpenedGroups(const core::OpenReport &report);
    // Why the file `path` was not: "немає програми для файлів .xyz".
    static QString openReason(const QString &path, const core::platform::OpenResult &result);
};

} // namespace duo::app

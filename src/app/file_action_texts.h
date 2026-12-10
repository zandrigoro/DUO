#pragma once

#include <QCoreApplication>
#include <QString>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"

namespace duo::app {

// The words of delete, rename and new folder (task 022), translated. No widgets here, so the
// tests read the same texts the window shows.
class FileActionTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::FileActionTexts)

public:
    // The question before deleting for good, as rich text (names are escaped).
    static QString deleteQuestion(const core::DeleteRequest &request);
    // The red line under the rename editor; empty for a good name.
    static QString nameProblem(const core::NameCheck &check);

    // The name a new folder gets: "Нова папка".
    static QString newFolderName();

    // The status bar after the actions.
    static QString renamed(const QString &from, const QString &to);
    static QString notRenamed(const QString &reason);
    static QString folderCreated(const QString &name);
    // `folder`: where the new folder was to be.
    static QString folderNotCreated(const QString &folder, const core::FileActionResult &result);
    // Why `name` was not renamed: a wrong new name, or what the system said.
    static QString renameReason(const QString &name, const core::FileActionResult &result);

    // The clipboard (task 026).
    // "Скопійовано шлях: C:/…", "Скопійовано шляхи: 3"; `text` is what was copied.
    static QString copiedAs(core::CopyAs as, qsizetype count, const QString &text);
    static QString noFilesToPaste();    // "У буфері обміну немає файлів"
    static QString alreadyInFolder();   // "файли вже в цій папці"
    static QString clipboardRefused();  // another program holds the clipboard
};

} // namespace duo::app

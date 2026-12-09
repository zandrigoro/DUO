#pragma once

#include <QCoreApplication>
#include <QString>

#include "duo/core/actions/file_actions.h"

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
};

} // namespace duo::app

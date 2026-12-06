#pragma once

#include "duo/core/model/workspace.h"

#include <QStringList>

namespace duo::app {

// Start folders from the command line: --left <path> and --right <path> (for testing; not
// shown in the UI). An empty path means the default.
struct StartFolders
{
    QString left;
    QString right;
};
StartFolders parseStartFolders(const QStringList &arguments);

// The workspace the window starts with (in memory, not saved):
// left pane shows the home folder, right pane the temporary folder, unless given.
core::Workspace createStartWorkspace(const StartFolders &folders = {});

} // namespace duo::app

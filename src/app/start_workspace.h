#pragma once

#include "duo/core/model/workspace.h"

#include <QStringList>

namespace duo::app {

// Start folders from the command line: --left <path> and --right <path>, and the view mode
// of each pane: --left-view icons|table, --right-view icons|table, and --all-columns (every
// table column shown in both panes), and --tree (the folder tree shown in both panes)
// (for testing and the probes; not shown in the UI).
// An empty path means the default; the default view is a table with the default columns.
struct StartFolders
{
    QString left;
    QString right;
    core::ViewMode leftView = core::ViewMode::Table;
    core::ViewMode rightView = core::ViewMode::Table;
    bool allColumns = false;
    bool tree = false;
};
StartFolders parseStartFolders(const QStringList &arguments);

// The workspace the window starts with (in memory, not saved):
// left pane shows the home folder, right pane the temporary folder, unless given.
core::Workspace createStartWorkspace(const StartFolders &folders = {});

} // namespace duo::app

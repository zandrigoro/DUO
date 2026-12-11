#pragma once

#include "duo/core/model/workspace.h"

#include <QStringList>

namespace duo::app {

// Start folders from the command line: --left <path> and --right <path>, and the view mode
// of each pane: --left-view icons|table, --right-view icons|table, and --all-columns (every
// table column shown in both panes), --tree (the folder tree shown in both panes), and
// --tabs N (each pane gets N tabs: the even ones show its start folder, the odd ones that
// folder's parent; the first is active)
// (for testing and the probes; not shown in the UI).
// The saved state (task 017): --state <file> reads and writes that file instead of the usual
// one, --no-state starts without reading or writing any.
// An empty path means the default; the default view is a table with the default columns.
struct StartFolders
{
    QString left;
    QString right;
    core::ViewMode leftView = core::ViewMode::Table;
    core::ViewMode rightView = core::ViewMode::Table;
    bool allColumns = false;
    bool tree = false;
    int tabs = 1;
    QString stateFile;
    bool noState = false;
    // Any of the start folder or view options above was given.
    bool startOptions = false;
    // --lang <code> (else the DUO_LANG environment variable): the UI language, "en" for English
    // without any translation, for pictures and probes (task 033). Empty: the system language.
    QString language;
};
StartFolders parseStartFolders(const QStringList &arguments);

// The file of the saved state, or empty when none is read or written:
// --no-state: none; --state <file>: that file; otherwise none when DUO runs for a probe (a
// DUO_*_PROBE environment variable) or with start folder or view options, so tests and probes
// never touch the user's state; else "state.json" in the per-user app data folder.
QString stateFilePath(const StartFolders &folders);

// The file of the history journal (task 018): "history.json" next to the state file; empty
// (no history file) when there is no state file.
QString historyFilePath(const QString &stateFile);

// The workspace the window starts with when there is no saved state:
// left pane shows the home folder, right pane the temporary folder, unless given.
core::Workspace createStartWorkspace(const StartFolders &folders = {});

} // namespace duo::app

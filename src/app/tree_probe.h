#pragma once

#include "duo/core/tree/pane_tree.h"

namespace duo::app {

class MainWindow;

// Folder tree measurement hook, used only by tools/tree-probe.
// When the environment variable DUO_TREE_PROBE holds a file path, the app writes timed events
// of the left pane's tree to that file (wall clock, microseconds since 1970-01-01 UTC) and
// runs a fixed script, then quits:
// - always: "follow_done" when the tree shows and selects the left pane's start folder;
// - with DUO_TREE_PROBE_EXPAND=<folder> (a child of the start folder): a memory point, the
//   folder expanded as by a click on its arrow, "children_shown" when its subfolders are
//   painted, another memory point, then Page Down in the tree every 16 ms for 5 s with each
//   frame timed. With DUO_TREE_PROBE_GRAB=<file.png> also a picture of the left pane right
//   after the expand, while the folder is still being read;
// - with DUO_TREE_PROBE_DROPDOWN=1 instead (task 014): the drop-down of the last address
//   segment opened as by a press on its arrow ("dropdown_click", "dropdown_shown" when its
//   list is painted with the folders), then three letters typed into its search field, 0.7 s
//   apart ("filter_key_N", "filter_shown_N" when the list is painted again).
// Without the variable it does nothing.
void installTreeProbe(MainWindow &window, const core::WindowLayoutState &state,
                      core::PaneTree &leftTree);

} // namespace duo::app

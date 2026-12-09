#pragma once

#include "duo/core/list/pane_list.h"

namespace duo::app {

class MainWindow;

// List measurement hook, used only by tools/list-probe.
// When the environment variable DUO_LIST_PROBE holds a file path, the app writes timed events
// of the left pane's list to that file (wall clock, microseconds since 1970-01-01 UTC):
// first rows painted, full list painted, then it runs a fixed script in the view the left
// pane starts with (table, or icons with --left-view icons): sorts, two presses of the view
// mode button (to the other mode and back), Page Down scrolling, scrollbar dragging; it
// writes the measured times and quits.
// With DUO_LIST_PROBE_SELECT set it runs the selection of task 023 instead, in the table and in
// the icons: Ctrl+A, invert, a half of the files scattered by another sort, each with the repaint
// and the pane status line; with DUO_LIST_PROBE_SELECT=copy at last F5 on all of them (into the
// right pane's folder), timed until the window is free again, and quits.
// Without the variable it does nothing.
void installListProbe(MainWindow &window, core::PaneList &leftList);

} // namespace duo::app

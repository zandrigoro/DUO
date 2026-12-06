#pragma once

#include "duo/core/list/pane_list.h"

namespace duo::app {

class MainWindow;

// List measurement hook, used only by tools/list-probe.
// When the environment variable DUO_LIST_PROBE holds a file path, the app writes timed events
// of the left pane's list to that file (wall clock, microseconds since 1970-01-01 UTC):
// first rows painted, full list painted, then it runs a fixed script (sorts, Page Down
// scrolling, scrollbar dragging), writes the measured frame times, and quits.
// Without the variable it does nothing.
void installListProbe(MainWindow &window, core::PaneList &leftList);

} // namespace duo::app

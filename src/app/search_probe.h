#pragma once

namespace duo::core {
class PaneList;
}

namespace duo::app {

class MainWindow;

// Search timing hook (task 035). Without its environment variable it does nothing.
//
// DUO_SEARCH_PROBE=<log file>, DUO_SEARCH_PROBE_DATA=<folder>: makes a tree there once (100 folders of 99 folders
// each, 10,000 folders, 10 files in each, 100,000 files; one folder in ten has a "report" file), shows it in the
// left pane and then, with keys sent to the search field as the keyboard would:
// - types a filter of the shown folder, one key every 120 ms;
// - ticks "in subfolders" and types "report": for each key the longest time the window's thread was away, the
//   time from the last key to the first results and to the end, and the longest time away while results came;
// - searches again and presses Esc in the list after 400 ms: the time until the search says it stopped and its
//   worker has ended.
// Writes the numbers to the log and quits. DUO_SEARCH_SHOTS=<folder>: also saves pictures of the window there
// (the filter, a running search, a finished one).
void installSearchProbe(MainWindow &window, core::PaneList &leftList);

} // namespace duo::app

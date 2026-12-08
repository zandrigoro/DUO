#pragma once

#include "duo/core/history/history_journal.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/tree/pane_tree.h"

namespace duo::app {

class MainWindow;

// Double-click measurement hook, used only by tools/click-probe (task 013-fix-1).
// When the environment variable DUO_CLICK_PROBE holds a file path, the app:
// - logs every mouse press, release and double-click Qt delivers (event type, button,
//   buttons, Qt time stamp, receiver), and the views' doubleClicked signals;
// - runs a fixed script of cases (folder row in the table and in the icons, tree node; in the
//   active and in the inactive pane). For each case it prepares the pane, waits until it is
//   read and painted, writes "target <case> <x> <y>" (screen pixels of the point to click),
//   waits 1.5 s for the clicks of the tool, then writes "result <case> opened|not_opened
//   navigations <n>". DUO_CLICK_PROBE_FOLDER is the work folder (with target/inner in it).
// DUO_CLICK_PROBE_POPUPS set: the popup cases instead (016-fix-1, 016-fix-2; task 018 adds
// the history journal of both panes). DUO_CLICK_PROBE_POPUPS=typing: the address typing
// script (task 018): the tool types into the address field (Ctrl+L, text, ↓, Enter) and the
// app writes where it went.
// Without the variable it does nothing.
void installClickProbe(MainWindow &window, core::WindowLayoutState &state,
                       core::PaneList &leftList, core::PaneList &rightList,
                       core::PaneTree &leftTree, core::PaneTree &rightTree,
                       core::HistoryJournal &journal);

} // namespace duo::app

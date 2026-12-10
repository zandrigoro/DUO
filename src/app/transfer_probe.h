#pragma once

#include <memory>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/platform/default_app_launcher.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

class MainWindow;

// Transfer measurement and screenshot hooks (task 020). Without their environment variables
// they do nothing.
//
// DUO_TRANSFER_PROBE=<log file>: after the first paint, copies DUO_TRANSFER_PROBE_SOURCE (a
// file or a folder) into the folder DUO_TRANSFER_PROBE_TARGET through the app's queue, with
// its progress in the status bar. A 10 ms timer measures how long the UI thread was away (the
// longest gap, gaps over 50 ms). Writes when the counting ended, the time, the bytes per
// second and those numbers, then
// quits (DUO_TRANSFER_PROBE_KEEP=1: stays open, for resize-probe during a copy).
//
// DUO_TRANSFER_SHOTS=<folder>: builds its own data under DUO_TRANSFER_SHOTS_DATA (an empty
// folder), runs the scenes of task 021 (the cards of 3.1, 3.2, 3.7 and of one file, the list
// windows, the card with marked rows, "Подробиці", three rows, every state of the status bar),
// clicks through them, and saves pictures of the windows in the smallest and in a wide window;
// DUO_TRANSFER_SHOTS_THEME=light|dark picks the theme. DUO_TRANSFER_SHOTS_LOG=<file> records
// each check as PASS or FAIL: one status bar height, a panel as high as its rows whatever
// window is open, bars of one length, what each click did. The scenes use a slow file system
// with fake failures (transferProbeFileSystem), so they look the same on every run.
//
// DUO_TRANSFER_SHOTS_SCENES=actions runs the scenes of task 022 instead: the rename editor in
// the table and the icons, the new folder, the delete row, the questions before deleting for
// good, and the status bar after each action.
//
// DUO_TRANSFER_SHOTS_SCENES=selection runs those of task 023: several items selected in the table
// and the icons with the mouse, the keys and a rubber band, the pane status line, and F5, F2 and
// Delete on them.
//
// DUO_TRANSFER_SHOTS_SCENES=status runs those of task 024: every scenario of the mockup with its
// texts word for word (the interface in Ukrainian), one height of the status bar, its columns
// under those of the panel rows, the one toggle, and F5 / F6 inside one folder.
//
// DUO_TRANSFER_SHOTS_SCENES=undo runs those of task 025: Ctrl+Z and Ctrl+Y after a copy, a move, a
// delete and a rename, the links of the status bar, the menu, the question without a Trash, and
// the keys in a text field (the interface in Ukrainian).
//
// DUO_TRANSFER_SHOTS_SCENES=clipboard runs those of task 026: Ctrl+C, Ctrl+X and Ctrl+V between the
// panes and in one folder, the faded items, Ctrl+Shift+C, the menu, and the keys in a text field
// (the interface in Ukrainian). It uses the real clipboard: what was on it is lost.
//
// DUO_TRANSFER_SHOTS_SCENES=open runs those of task 027: the keyboard in the list at the start, the
// new files with Shift+F4 and from the menu, and the files that Enter and a double-click open (the
// interface in Ukrainian). No program is started: a fake launcher answers by the file's name.
//
// DUO_TRANSFER_LIST_PROBE=<log file>: the conflict list with 100,000 files, scrolled for five
// seconds by the wheel's step and for five from end to end; writes the frame times.
void installTransferProbe(MainWindow &window, core::TransferQueue &queue,
                          core::WindowLayoutState &state);

// The file system for the screenshot scenes, or nullptr (the local disks) without
// DUO_TRANSFER_SHOTS.
std::shared_ptr<core::platform::TransferFileSystem> transferProbeFileSystem();

// The fake launcher of the same scenes, or nullptr (the programs of the system).
std::shared_ptr<core::platform::DefaultAppLauncher> transferProbeLauncher();

} // namespace duo::app

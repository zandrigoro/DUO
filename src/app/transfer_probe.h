#pragma once

#include <memory>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

class MainWindow;

// Transfer measurement and screenshot hooks (task 020). Without their environment variables
// they do nothing.
//
// DUO_TRANSFER_PROBE=<log file>: after the first paint, copies DUO_TRANSFER_PROBE_SOURCE (a
// file or a folder) into the folder DUO_TRANSFER_PROBE_TARGET through the app's queue, with
// the transfers list open. A 10 ms timer measures how long the UI thread was away (the
// longest gap, gaps over 50 ms). Writes when the counting ended, the time, the bytes per
// second and those numbers, then
// quits (DUO_TRANSFER_PROBE_KEEP=1: stays open, for resize-probe during a copy;
// DUO_TRANSFER_PROBE_NO_LIST=1: the list stays closed, only the status bar block shows).
//
// DUO_TRANSFER_SHOTS=<folder>: builds its own data under DUO_TRANSFER_SHOTS_DATA, runs fixed
// scenes (a copy in the status bar, two tasks in the list, a conflict, failed files, not
// enough space, a conflict below other tasks in the smallest window, a click on "something
// failed") and saves a screenshot of the window for each; DUO_TRANSFER_SHOTS_THEME=light
// |dark picks the theme. Scenes 8-10 (020-fix-5) repeat the author's case (a folder copied,
// then copied back) and check in the real app that the list opens and closes by itself, that
// a task that ended well leaves the list and its result waits in the block for the next click
// or key, and that a failed task stays until the list is hidden; they are taken in the smallest and in a
// wide window. Scenes 11-13 (020-fix-6) check one line per task: two active tasks with one
// paused and "Cancel all", a long route shortened in the middle in the smallest window, ⌄ and
// Escape hiding the panel, and the author's move of 67 objects waiting for a decision at
// 785x597. Scenes 14-16 (020-fix-7): a waiting card in view below two other tasks, F5 pressed
// eight times, a failed row without "Remove", and hiding the list as "seen". Scenes 18-21
// (020-fix-8, docs/design/transfer-conflicts.md): one question for 140 different files with
// its four answers, one different file with its size and date, the list "Вирішити для
// кожного…" with its check boxes, and a result line with only the parts that apply.
// DUO_TRANSFER_SHOTS_LOG=<file> records each check as PASS or FAIL, and whether the
// row that needs attention is wholly in view. The scenes use a slow file system with fake
// failures and fake free space (transferProbeFileSystem), so they look the same on every run.
void installTransferProbe(MainWindow &window, core::TransferQueue &queue,
                          core::WindowLayoutState &state);

// The file system for the screenshot scenes, or nullptr (the local disks) without
// DUO_TRANSFER_SHOTS.
std::shared_ptr<core::platform::TransferFileSystem> transferProbeFileSystem();

} // namespace duo::app

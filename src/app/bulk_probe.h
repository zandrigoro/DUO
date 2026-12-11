#pragma once

#include <memory>

#include "duo/core/actions/file_clipboard.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

class MainWindow;

// F5, F6, Delete (task 028), paste and "Повторити" (task 029) on very many files. Without its environment variable it does nothing.
//
// DUO_BULK_PROBE=<log file>, DUO_BULK_PROBE_DATA=<empty folder>: makes DUO_BULK_PROBE_FILES (100,000)
// small files there, selects them all and copies them, moves them, deletes them, pastes them
// (copied in DUO, by another program, cut in DUO), repeats a copy that failed for all of them, and drops them
// as another program would (task 031). For each writes
// the time from the key to the painted status bar line, and the longest time the window's thread was
// away: while the task is prepared (from the key to the end of the counting), at work, and after its
// end. Then quits. DUO_BULK_PROBE_KEEP=1 only makes the files and opens them, for a try by hand.
void installBulkProbe(MainWindow &window, core::TransferQueue &queue, core::PaneList &leftList);

// The local disks with a fake Trash in the data folder; nullptr without the probe.
std::shared_ptr<core::platform::TransferFileSystem> bulkProbeFileSystem();
// A clipboard of its own, so the one of the system stays as it is; nullptr without the probe.
std::unique_ptr<core::SystemClipboard> bulkProbeClipboard();

} // namespace duo::app

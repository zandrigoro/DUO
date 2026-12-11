#pragma once

#include <memory>

#include "duo/core/actions/file_clipboard.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

class MainWindow;

// DUO closes cleanly (task 034), for tests/tst_quit. Without its environment variable it does nothing.
//
// DUO_QUIT_PROBE=<log file>, DUO_QUIT_PROBE_SCENE=plain|stop|keep|endsession, started with --left <src>
// --right <dst> --state <file>. Shows the window minimized, copies "small.txt" from the left pane to the
// right one and waits for it, copies and pastes "paste.txt", opens the transfers panel (for two slow
// copies of "slow-a.bin" and "slow-b.bin" into the folder "panel" beside the right one). Then:
// - plain: closes the window;
// - stop: starts a slow copy of "slow.bin", closes the window and answers "Stop and close";
// - keep: the same, answers "Don't close", checks that the copy goes on, waits for its end and closes
//   again (no question then);
// - endsession: starts the slow copy and writes "running"; the test then ends the session as Windows
//   does at shutdown (WM_QUERYENDSESSION, WM_ENDSESSION).
// Writes "PASS …" / "FAIL …" lines and "closing" to the log. DUO_QUIT_PROBE_SHOT=<file.png>: a picture of
// the question, in the dark theme.
void installQuitProbe(MainWindow &window, core::TransferQueue &queue, core::WindowLayoutState &state);

// The local disks; a file named "slow…" is copied slowly (64 KiB blocks, 30 ms each). nullptr without the probe.
std::shared_ptr<core::platform::TransferFileSystem> quitProbeFileSystem();
// A clipboard of its own, so the one of the system stays as it is; nullptr without the probe.
std::unique_ptr<core::SystemClipboard> quitProbeClipboard();

} // namespace duo::app

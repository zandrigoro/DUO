#pragma once

class QWidget;

namespace duo::core {
class StateStore;
}

namespace duo::app {

// Save timing hook, used only for the task 017 measurement (startup-probe README).
// When the environment variable DUO_STATE_PROBE holds a file path, DUO waits until the window
// has been shown for a while, measures the longest gap of a 1 ms timer for one second without
// saving, then saves the state 20 times (StateStore::saveNow, 250 ms apart) while measuring
// the same, writes the times to that file and quits. Lines:
//   save <n> snapshot_ms <UI thread> write_ms <worker thread> bytes <file size>
//   idle_longest_gap_ms <ms>
//   saving_longest_gap_ms <ms>          (any gap during the 5 s of saving)
//   gap_holding_a_save_longest_ms <ms>  (the gaps in which a save ran)
// Without the variable it does nothing.
void installStateProbe(QWidget &window, core::StateStore &store);

} // namespace duo::app

#pragma once

namespace duo::core {
class HistoryJournal;
class WindowLayoutState;
}

namespace duo::app {

class MainWindow;

// History timing hook, used only for the task 018 measurement. When the environment variable
// DUO_HISTORY_PROBE holds a file path, DUO fills the journal with 1,000 places, then:
// - opens the journal popup of the left pane 20 times (as a press on ▾ does) and measures the
//   time from the call to the end of the popup's first paint;
// - types a text into the popup's search field, one key event per character, and measures
//   each character from the key event to the end of the list's repaint;
// - does the same in the address field in edit mode (the list under the field).
// It writes the times to that file and quits. Lines:
//   open <n> ms <ms>
//   popup_key <n> '<char>' rows <rows> ms <ms>
//   address_key <n> '<char>' rows <rows> shown <0|1> ms <ms>
//   summary <what> median_ms <ms> longest_ms <ms>
// DUO_HISTORY_SHOTS holding a folder instead: the pictures of the task 018-fix-2 report (the
// tab and address rows with their buttons; the journal popup, filtered; the list under the
// address; "All tabs" with more than 10 tabs), grabbed from the screen area of the window
// into that folder, names ending in the scale ("-100", "-150"); then it quits.
// Without the variables it does nothing.
void installHistoryProbe(MainWindow &window, core::HistoryJournal &journal,
                         core::WindowLayoutState &state);

} // namespace duo::app

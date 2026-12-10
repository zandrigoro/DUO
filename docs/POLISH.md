# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- Paste of 100,000 files copied in another program (Ctrl+V): after 031, 176 ms to the status bar line (target 200 met),
  gap 75 ms (target 50 not met). The time is the reading of 100,000 names and the queue task on the window's thread
  (report 031). A drop of the same files meets both targets (131 / 38 ms); its drag coming in takes 77 ms.
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029, cause not looked for).
- `resize-probe` knows only the main monitor; it should take the laptop's built-in screen (WORKFLOW rule).

# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- **Times line up in date columns** (author, 2026-12-12): with a 24-hour format the hour always has two digits
  ("09:03", not "9:03" from the system short format); with a 12-hour format ("9:03 PM") the hour is padded with a figure
  space (U+2007) so the column lines up; digits of equal width (tabular figures) in Modified, Created, Accessed. Seconds
  and the date part stay as the system format says.
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029). Not seen again in task 033: two runs of the
  bulk probe with 100,000 files (main and 033, same session) gave at most 83-94 ms for a paste of a cut and 52-54 ms for a
  Retry, so the cause was not found. The bulk probe now has `DUO_BULK_PROBE_SLOW=1`: it logs the event the window was in
  when it did not answer for 100 ms or more. Run it again when the gap shows up.

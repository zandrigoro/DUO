# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029). Not seen again in task 033: two runs of the
  bulk probe with 100,000 files (main and 033, same session) gave at most 83-94 ms for a paste of a cut and 52-54 ms for a
  Retry, so the cause was not found. The bulk probe now has `DUO_BULK_PROBE_SLOW=1`: it logs the event the window was in
  when it did not answer for 100 ms or more. Run it again when the gap shows up.
- "Opened 1 of 4 files, for three different reasons" (opening several files) has no "Подробиці" to list the reasons
  (task 033 counts them in the line, as for transfers).
- **Drop from Chrome's download list fails** (author, 2026-12-11, screenshots): dragging a file from chrome://downloads
  into a pane gives "Не вдалося скопіювати «dry-chopped-…876.avif» з «Нова папка» у «.tmpqCrfRE»: змінився під час
  копіювання"; the file is not copied. It happens only for files the author had edited after the download; untouched
  downloads copy fine. Nothing writes the file during the drop, so DUO must copy it. Likely cause: Chrome's drag
  carries the size/date of its download record (file descriptor), DUO takes them as the source's expected state, and the
  real file differs. Find the cause; compare "changed while copying" only against what DUO itself read from the disk
  when the copy started, never against data from the drag. Explorer copies the same drag (author checked).

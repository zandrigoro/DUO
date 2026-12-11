# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029). Not seen again in task 033: two runs of the
  bulk probe with 100,000 files (main and 033, same session) gave at most 83-94 ms for a paste of a cut and 52-54 ms for a
  Retry, so the cause was not found. The bulk probe now has `DUO_BULK_PROBE_SLOW=1`: it logs the event the window was in
  when it did not answer for 100 ms or more. Run it again when the gap shows up.
- DUO crashes when it quits (0xC0000005 / exit 139), also on `main` (seen in task 033 after the shots probe, the bulk
  probe and a plain close of the window). Cause not looked for.
- "Opened 1 of 4 files, for three different reasons" (opening several files) has no "Подробиці" to list the reasons
  (task 033 counts them in the line, as for transfers).
- **New file by its name** (author, 2026-12-11): replace the "Новий файл" submenu (.txt / .md / Інший файл…) with one
  command. **Shift+F7** (pairs with F7 = new folder; shown in the Menu) and **Shift+F4** (kept for Total Commander
  users) open the name editor right in the pane; the typed extension decides the type ("звіт.md", "список.csv").
  The editor starts with "Новий файл.txt" (".txt" visible, the part before it selected); the name is taken exactly as typed, so deleting ".txt" gives a file with no extension (author). If the system has a template for that extension (Windows
  "ShellNew" of the Explorer "New" menu, e.g. .docx/.xlsx; Linux XDG Templates folder), the file is made from it so
  it opens without a "damaged file" error; otherwise empty. Template lookup goes behind the Platform layer. Taken
  name → "(2)" as now; Esc creates nothing; one Ctrl+Z step removes it (as in 027).
- **Drop from Chrome's download list fails** (author, 2026-12-11, screenshots): dragging a file from chrome://downloads
  into a pane gives "Не вдалося скопіювати «dry-chopped-…876.avif» з «Нова папка» у «.tmpqCrfRE»: змінився під час
  копіювання"; the file is not copied. It happens only for files the author had edited after the download; untouched
  downloads copy fine. Nothing writes the file during the drop, so DUO must copy it. Likely cause: Chrome's drag
  carries the size/date of its download record (file descriptor), DUO takes them as the source's expected state, and the
  real file differs. Find the cause; compare "changed while copying" only against what DUO itself read from the disk
  when the copy started, never against data from the drag. Explorer copies the same drag (author checked).

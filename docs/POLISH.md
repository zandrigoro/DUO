# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- **Viewer gutter and frame** (manager, review of 037): the line number gutter of the text viewer is much wider than the
  numbers need (size it to the digits of the last line); the viewer has no pane frame, so it looks unlike the list pane
  it replaces (same frame and status line style as a pane).
- **Build notes say VS 2022** (manager, review of 037): `docs/BUILDING.md` still tells to open "Developer PowerShell for
  VS 2022"; the laptop and AGENTS.md use the Visual Studio 18 x64 shell. Make them agree.
- **"In subfolders" with an empty field = flat view** (author, 2026-12-12): ticking it with nothing typed lists every
  file and folder of the folder and its subfolders in one list with the Folder column (streamed, Stop, filters work).
  Today nothing happens without text. **The tick is off by default and turns itself off when the tab goes to another
  folder**, with or without text (replaces "the tick stays on for the tab" of 2026-12-11), so passing through C:\ never
  starts a walk of the whole disk.
  The control becomes a **toggle button "Include subfolders" / «Разом з підпапками»** (author, 2026-12-12) at the
  **start** of the search row, before the field: `[Include subfolders] [Filter by name] [Filters ▾] [chips]`. It is lit
  (accent background, like the other toggle buttons of DUO) while on; no check box inside it. Ins in the field still
  switches it; tooltip names Ins.
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029). Not seen again in task 033: two runs of the
  bulk probe with 100,000 files (main and 033, same session) gave at most 83-94 ms for a paste of a cut and 52-54 ms for a
  Retry, so the cause was not found. The bulk probe now has `DUO_BULK_PROBE_SLOW=1`: it logs the event the window was in
  when it did not answer for 100 ms or more. Run it again when the gap shows up.

## Done
- **Times line up in date columns** (author, 2026-12-12): with a 24-hour format the hour always has two digits
  ("09:03", not "9:03" from the system short format); with a 12-hour format ("9:03 PM") the hour is padded with a figure
  space (U+2007) so the column lines up; digits of equal width (tabular figures) in Modified, Created, Accessed. Seconds
  and the date part stay as the system format says.

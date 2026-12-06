# 011: Column chooser, file-system columns, minimum column widths

Status: done (PR #24, accepted 2026-12-06)
Roadmap item: C3 (Qt), third part (columns). The tree comes in a later task.
Depends on: 010 (PR #21)

## Goal
The user chooses which columns the table shows, in one place, and every column has a sensible minimum width. New columns are the ones the file system gives cheaply: **Created**, **Accessed**, **Attributes**. Column set, order and widths live in the tab's `ViewState` (Core); the window only shows them. Speed and live resize stay as measured in 008-010.

## Context
- `docs/DECISIONS.md` (Name without extension + "Ext" column, 2026-12-06; button text shows the result; unavailable actions hidden, not greyed).
- From the author's feature inventory (quoted, these are the rules):
  - "**One column button in the empty header cell above the icon column** (at the top the column presets, below the list of columns with check boxes and a search field; **the menu does not close after a click**) instead of '+' and 'Columns ▾'; **the same by right-click on the header**."
  - Fields kept: created, last access, attributes, (photo, audio, document fields: later). "Attributes" on Linux and macOS show the **access permissions**.
  - Presets ("basic", "photo", "documents") need the metadata columns: **later task**. In this task the menu has no preset section yet (do not show an empty or greyed section).
  - Sort: empty values at the end.
  - Per-folder view memory: later task (here only the tab's `ViewState` in memory).
- Author's request (2026-12-06): "**good minimum column widths**".
- 010 added `CellPixmapCache` (cleared on model changes) and the resize frame timing (`DUO_RESIZE_PROBE`); keep both working.
- CI: the Linux "Build" step hung twice (once in 008-fix-1, once in PR #18, over 40 minutes; normal is about 3). See Scope 6.

## Scope
1. **Core**:
   - Columns: Name (always shown, cannot be hidden), Ext, Size, Modified, **Created**, **Accessed**, **Attributes**. Default set: Name, Ext, Size, Modified (as now).
   - Created / Accessed: read with the listing through the Platform lister of 008 (Windows `FindFirstFileExW` already returns them; other systems through the Unix lister; birth time where the OS gives it, else empty). Formatted like Modified; empty values last when sorting.
   - Attributes: Windows letters in a fixed order **R H S A** (read-only, hidden, system, archive; a missing one is "-", e.g. "-H-A"); Linux and macOS `rwxr-xr-x` style. Sort by the shown text. Read with the listing (no extra call per file).
   - `ViewState.columns`: visible columns, their order and widths. Operations: show/hide a column, move a column, set a width. One change notification per real change, none on a no-op. Name cannot be hidden; the last visible column besides Name can be hidden.
   - Minimum width per column (in Core as a rule the view applies, computed by the App from font metrics): Name fits about 12 average characters plus the icon; Ext fits "xxxxx"; Size fits the longest size text of the current locale ("999 MB" style, not raw bytes); dates fit the locale's short date and time; Attributes fit "rwxr-xr-x". A user cannot drag a column below its minimum.
2. **App**:
   - The column button in the header cell above the row icons (left end of the header; a small self-drawn icon, tooltip "Columns"). Right-click anywhere on the header opens the same menu.
   - The menu: a search field at the top (filters the column list as you type), then the columns with check boxes in their current order. Clicking an item toggles the column and **the menu stays open**. Esc or a click outside closes it. Name is not listed (always shown).
   - Columns can be reordered by dragging the header; Name stays first.
   - Header and menu texts through `tr()`: "Created", "Accessed", "Attributes" (Ukrainian "Створено", "Доступ", "Атрибути"), "Columns", search placeholder "Find a column".
3. **Tests** (Core): show/hide/move/width notify once and not on a no-op; Name cannot be hidden or moved from the first place; minimum width is enforced; Attributes text on each OS family (fake data); Created/Accessed empty values sort last; the 101,000-row prepare time with all columns on is within 20 % of 008's.
4. **Probes**: list-probe with **all columns on** (table) within the 008 limits; resize-probe `--steps 10` with all columns on, 202 and 101,000 objects: 0 mismatched and no frame over 16 ms while dragging (as in 010).
5. Keep everything from 005-010 (startup, first maximize, icon view).
6. **CI hang**: add `timeout-minutes` to the CI jobs (about 3x the normal time, e.g. 20 minutes) so a hung job fails instead of running for hours, and look for the cause of the Linux build hang (for example a parallel build running out of memory on the runner: check the logs of the hung runs if still available). Fix it if the cause is clear; otherwise describe what you found.

## Out of scope
Presets and metadata columns (photo, audio, documents); "Tags" and "Comments" columns; per-folder view memory and "Reset view"; column filters; icon view changes; the tree.

## Acceptance criteria
1. Column state lives only in Core; the menu and the header only show it (review).
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals in the log; 0 warnings; jobs have a timeout.
3. The menu stays open while toggling several columns; right-click on the header opens it; search filters the list (screenshots).
4. Minimum widths: a screenshot of every column dragged to its minimum, all texts readable (Ukrainian UI).
5. Probe numbers of Scope 4 in the report.
6. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Click the small button at the left end of the column header: a menu with the columns opens. Tick "Створено" and "Атрибути": both appear, and the menu stays open. Press Esc.
2. Right-click the header: the same menu opens. Type "дост" in its search field: only "Доступ" is left.
3. Drag the border of each column to make it as narrow as possible: the column stops at a width where its text is still readable.
4. Drag the "Розмір" header to another place: the column moves. "Ім'я" always stays first.
5. Drag the window edges with all columns on: still smooth.
Reply to the manager with: works / what is wrong, per number.

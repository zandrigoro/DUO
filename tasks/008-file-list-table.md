# 008: File list, table view of a local folder

Status: done (with fix 008-fix-1, PR #15)
Roadmap item: C3 (Qt), first part (table view). Icon view, column chooser and the tree come in later tasks.
Depends on: 007 (PR #11)

## Goal
The list part of each pane shows the real content of the pane's active tab folder as a **table**: base columns, sorting, a "Show hidden" switch, reading in the background, and smooth work with **100,000 objects**. State (rows, sort, columns, hidden switch) lives in Core; the window only shows it. Speed is the main criterion: the author is very sensitive to lag.

## Context
- SPEC section 4 (state in Core, Platform layer), section 5 (pane body: list with columns; pane status bar), `docs/DECISIONS.md`.
- Core from task 006 already has the folder contract: `FolderSource`, `LocalFolderSource` (reads on a thread pool, in batches, cancellable, lists hidden entries too), `FolderReadResult` (items or "unavailable" with a reason), `FolderItem`, and `ViewState` / `SortState` / `ColumnState` on each tab. Use them; extend them if needed, do not duplicate them.
- From the author's feature inventory (quoted, these are the rules):
  - Columns: width, sorting, extra metadata columns (later). "Sort: empty values at the end."
  - Hidden and system files: **one switch "Show hidden"**; the difference from "system" files is a setting (later).
  - Names are sorted by the alphabet of the user's language with **natural order of numbers** (file2 before file10). Dates, numbers and sizes are formatted from the **system locale**, never a fixed "dd.MM.yyyy".
  - Names are compared in normalized Unicode (on macOS Ukrainian "й", "ї" can be stored decomposed).
  - The view (mode, sort, columns) is remembered per folder automatically: **later task**; here sort and column widths are kept only in the tab's `ViewState` in memory.
- Manager defaults for this task (simple, standard; tell the manager in the report if something feels wrong): folders are always listed before files, in both sort directions; default sort Name ascending; clicking a column header sorts by it, clicking again reverses.

## Scope
1. **Core** (Qt Core only):
   - A list model for one tab (`QAbstractTableModel` is in Qt Core, so it is allowed): rows from a `FolderReadResult`, columns **Name, Size, Type, Modified**. Size empty for folders; Type = "Folder" or the file extension in upper case ("TXT"), "File" when there is none. Size and date text formatted with the system `QLocale`. Raw values available for sorting and tests.
   - Sorting in Core: by any of the four columns, both directions; folders first; names natural and locale-aware (`QCollator` with numeric mode), ties broken by name; empty values last. Sorting 100,000 rows must not block the UI thread for more than 50 ms (sort off the UI thread if needed, or prove the time).
   - Hidden filter: one app-wide "Show hidden" value in Core (default **off**), not saved between runs yet. Changing it updates both panes at once and keeps the focused row if it is still visible.
   - Reading: open the tab's folder with `LocalFolderSource`, show progress ("Reading... N objects") while it reads, cancel the read when the tab's folder changes or the pane is closed. An unavailable folder shows its reason in the list area as plain text (no dialog).
   - Sort and column widths changed by the user go into the tab's `ViewState` (one change notification per real change).
2. **App**: a `QTableView` (or `QTreeView` in flat mode, whichever is faster in your measurement; say which and why) in place of the list placeholder of each pane. Uniform row heights, no per-row widgets, no word wrap. Row icon: a generic folder or file icon (from the style; system file icons come later through the Platform layer). Keyboard: Up/Down, Page Up/Down, Home/End move the focus; type-ahead not needed yet. Single selection only (multi-selection is C6). The pane status bar shows "N objects" (with "N hidden" when some are hidden). "Show hidden" is a checkable item in the existing Settings popup.
3. **Start folders for testing**: command-line options `--left <path>` and `--right <path>` set the start folder of each pane (default stays home and temp). Not shown in the UI.
4. **Tests** (Core): sort by each column in both directions; folders first; natural order (`file2` < `file10`); Ukrainian names sort by Ukrainian alphabet (`є` after `е`, `ї` after `і`); composed and decomposed forms of the same name sort together; empty values last; hidden filter on/off; unavailable folder result; cancel on folder change; sort/width change updates `ViewState` once, no notification on a no-op.
5. **Probe** `tools/list-probe` (like the other probes): creates a temporary folder with 100,000 empty files (and 1,000 subfolders), starts the app with `--left` on it, and measures: (a) time from start to the first rows visible, (b) time to the full list, (c) longest UI-thread stall during reading and sorting (sort by Name, Size, Modified, both directions), (d) holding Page Down / dragging the scrollbar for 5 s: number of frames slower than 16 ms and the longest one, (e) memory of the process with the list open. Deletes the folder at the end.
6. Keep everything from 005/007: live resize without lag, startup speed, first maximize without black. Re-run those probes **with a 100,000-object folder open in the left pane** too.

## Out of scope
Opening folders by double-click or Enter, back/forward, address bar (C4); icon view and view switch buttons; column chooser and metadata columns; per-folder view memory; tree; multi-selection, rename, file operations; drag and drop; filtering by text; system file icons; file system watching and refresh; thumbnails.

## Acceptance criteria
1. Core links Qt Core only; rows, sort, columns and the hidden switch live only in Core (review).
2. Tests from Scope 4 pass; CI green on Windows, macOS, Linux with test totals in the log; 0 warnings.
3. Probe on Windows with 100,000 files: first rows visible under **500 ms**, full list under **2 s**, no UI-thread stall over **50 ms** during reading and each sort, scroll test with **no frame over 33 ms** and at most 1% of frames over 16 ms. Numbers in the report (also run on Linux in CI or locally if possible, and say which).
4. Probes from 005/007 still pass with the 100,000-object folder open: resize 10 px step 0 mismatched; warm start median under 300 ms (start with the default folders); first maximize at `--delay 0` 0 bad captures.
5. Sizes and dates follow the system locale (screenshot with Ukrainian system locale or an explanation of how it was checked).
6. All visible strings via `tr()`, including plural forms ("1 object", "2 objects", "5 objects" in Ukrainian: 1 об'єкт, 2 об'єкти, 5 об'єктів) with `%n`; `duo_uk.ts` has no unfinished entries (lrelease output in the report).
7. Screenshots in the PR: both panes with real folders, sorted by Size descending, "Show hidden" off and on, an unavailable folder, Dark theme.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Start DUO: the left pane shows your home folder, the right pane the temp folder, as a table with Name, Size, Type, Modified.
2. Click the column headers: the list sorts by that column; a second click reverses it. Folders stay on top. Names like "file2" and "file10" are in natural order.
3. Settings: switch "Show hidden" on and off: hidden files appear and disappear in both panes.
4. Run the list probe (the worker writes the exact command in the report): with 100,000 files, scroll with the mouse wheel and by dragging the scrollbar. It must feel instant, with no jerks.
5. With that folder open, drag the window edges and maximize: still smooth, no black screen.
Reply to the manager with: works / what is wrong, per number.

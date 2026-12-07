# 014: Address bar segments with folder drop-downs

Status: done (PR #33, accepted 2026-12-07)
Roadmap item: C4 (Navigation), second part. History journal ▾, refresh (Ctrl+R, watching) and vanished-folder recovery come in later tasks.
Depends on: 013 (PR #30)

## Goal
When not being edited, the address field shows the current path as clickable segments. A click on a segment opens that folder; a small arrow next to each segment opens a list of the folders inside it, with a search field, to look around and jump anywhere. Editing (Ctrl+L, typing a path) stays as in 013. Data and actions live in Core; the window only shows them. Speed, live resize and startup stay as measured in 008-013.

## Context
- From the author's feature inventory, "Адресний рядок" (quoted, these are the rules):
  - "**Path segments are clickable; next to each there is a drop-down list of the folders of that directory**, from which you can look at them and go to any of them."
  - "Decided: **at the top of the list a search field with the hint 'Почніть вводити назву…'**, **the cursor is in it at once**, the list is **filtered while typing**; **↑ ↓ move the selection, Enter goes there, Esc closes**; **for short lists (about 10 items) the field is not shown**."
  - "Also decided: **Ctrl+click on an item opens the folder in a new tab** (even if it is already open)" (later, with tabs in C5: now Ctrl+click does the same as a click).
  - "For search tabs and collections a caption is shown instead of the path, without drop-downs" (later, with those tabs).
- 013: `AddressField` (edit mode by click or Ctrl+L, Enter, Esc, "Папку не знайдено"), `PaneNavigator`, `TabHistory`, the selection rule after going up ("the folder you came from is focused"), the tree follows every move.
- DECISIONS: navigation buttons greyed in place (2026-12-07); a programmed double-click opens like a real one (013-fix-1).
- Hidden folders follow `ListSettings::showHidden()` (008), as in the tree.

## Scope
1. **Core**:
   - Segments of the current folder: list of (shown name, full path), from the root to the current folder. Windows: first segment the drive ("C:"), a UNC share as one first segment ("\\\\server\\share"); macOS and Linux: first segment "/". Names in normalized Unicode, as written on disk.
   - Folders of a segment for its drop-down: read on a worker thread through the existing folder source (folders only, natural order and locale collation like the list and tree, hidden per setting). Shown when ready; while reading the list shows "…"; an unreadable folder shows a short line ("Немає доступу" / "No access").
   - Filter: case-insensitive, NFC, matches anywhere in the name; the first match is selected.
   - Navigation from a segment or a drop-down item goes through the active tab (`navigateActiveTab`), one move, as 013. Going to an ancestor by its segment focuses the folder you came from (013 rule).
2. **App**:
   - The address field has two looks: **segments** (default) and **edit** (013). A click on the empty part of the field to the right of the segments, or Ctrl+L, switches to edit mode with the whole path selected; Esc or leaving the field returns to segments.
   - Each segment: its name as a flat button; between segments a small drawn arrow ›, which opens that segment's drop-down (the arrow turns ⌄ while open). A click on a name goes there; a click on the last segment (current folder) does nothing.
   - Drop-down: a popup list under the arrow. More than about 10 folders: a search field at the top with the hint "Почніть вводити назву…" ("Start typing a name…"), focused at once; 10 or fewer: no field. ↑ ↓ move, Enter or a click goes there, Esc closes, typing filters. The folder that is the next segment of the current path is marked (bold) and selected when the list opens. Long lists scroll; the popup is at most about 20 rows high and as wide as the longest name up to half the window.
   - Too long a path for the field: the first segments collapse into a "«" button at the left that opens a list of the hidden ancestor segments; the current folder and its parent are always shown. Nothing is elided inside a name unless a single name is wider than the field.
   - Ctrl+click on a segment or item: same as a click for now (new tab: C5).
   - Arrows and « are drawn (no font glyph lookups, as 012/013).
   - Texts through `tr()`, Ukrainian in `duo_uk.ts` with no unfinished entries.
3. **Tests** (Core): segments for Windows drive paths, UNC paths, "/" paths and a root (fake data where the OS is an argument, as `folderTreeRoots`); drop-down contents (folders only, order, hidden filter, unreadable folder); filter (NFC, case, middle of the name, first match selected); navigation from a segment and from an item: one move each, focus after going to an ancestor, tree follows once.
4. **Probes**: a segment drop-down of a folder with **10,000 subfolders**: click to list shown, longest UI stall (limit 50 ms), typing a filter letter to list updated (limit 50 ms). resize-probe `--steps 10` with the tree shown, 202 objects, a deep current folder (many segments): 0 mismatched, frames as `main` the same day. startup-probe warm median as `main` the same day.
5. Keep everything from 005-013.

## Out of scope
History journal ▾ (kept between runs); bookmarks ★; search 🔍; refresh and watching; vanished-folder recovery; new tab by Ctrl+click (C5); captions for search and collection tabs; archives.

## Acceptance criteria
1. Segment data, drop-down contents and navigation live in Core; the field only shows them (review).
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals and **no "not ok" line**; 0 warnings.
3. Screenshots (Ukrainian UI): segments of a deep path; an open drop-down with the search field and a typed filter; a short drop-down without the field; a long path with the « button.
4. Probe numbers of Scope 4 in the report, within the limits.
5. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Open a folder a few levels deep. The address shows the path as pieces. Click a piece in the middle: that folder opens, and the folder you came from is selected.
2. Click the small arrow › after a piece: a list of the folders inside opens. In a big folder (for example `C:\Windows`) a search field is there with the cursor in it: type a few letters, press ↓ and Enter. In a small folder there is no search field.
3. Press Ctrl+L: the address becomes a text again, as in 013. Press Esc: the pieces come back.

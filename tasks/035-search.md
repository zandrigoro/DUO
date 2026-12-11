# 035: Search part 1: name filter and search in subfolders

Status: done (PR #117, accepted 2026-12-12)
Roadmap item: C8 Search (part 1 of 2; part 2 is task 036, the filter menu).
Depends on: 034 (PR #111).
Branch: `task/035-search`, new pull request.

## Goal
One search field per pane. Typing narrows the current folder at once; the "in subfolders" tick looks for the same name
in all subfolders and shows the result in the same tab, as a normal list (sort, select, copy, move, delete, drag).
The author approved a clickable mockup: `docs/design/mockups/search.html` (open it in a browser; scenes 1-4 and the
English switch). It is the source of truth for the look and the texts; where this file and the mockup differ, this file
wins. The "Filters ▾" button and the chips of the mockup are task 036: **not** in this task.

## Scope
1. **Search row** under the address bar, per pane:
   - A lens button at the right end of the address bar and **Ctrl+F** (physical key, command catalog, shown in the Menu)
     show the row and put the cursor in the field. The button shows its state like the other toggle buttons. Clicking it
     again hides the row and clears the field.
   - The row: the field (placeholder "Filter by name" / «Фільтр за назвою», ✕ inside clears it), then the tick
     **"in subfolders"** / «у підпапках». Task 036 adds "Filters ▾" after the tick; leave the place for it.
   - Esc in the field: clears it; Esc in an empty field gives the keyboard back to the list (the row stays).
   - **Enter** in the field moves the keyboard to the list, cursor on the first row (it does not start anything).
2. **Name filter in the folder** (tick off): every typed letter narrows the list at once, with no delay. In a folder of
   100,000 items the typing stays smooth: the filtering runs off the UI thread if needed, the field never waits.
   - A name matches when it contains the text, any letter case (Unicode case folding, so "ЗВІТ" finds "звіт"), names
     compared in normalized Unicode (NFC). The text is matched against the whole name with extension.
   - `*` and `?` work as wildcards; with a wildcard the whole name must match ("*.pdf", "звіт_202?").
   - The matched part of the name is drawn in the accent colour, underlined (mockup). Not with wildcards.
   - The pane status line: "Showing 3 of 120" / «Показано 3 з 120». Nothing matched: the list shows "No names with “x” in
     this folder. Tick “in subfolders” (Ins) to look deeper." / «У цій папці немає назв із «x». Позначте «у підпапках»
     (Ins), щоб шукати глибше.»
   - Going to another folder clears the field (the tick stays).
3. **Search in subfolders** (tick on): the tick is switched by a click or by **Ins** while the cursor is in the field.
   - With text in the field and the tick on, DUO walks the current folder and all its subfolders and lists every item
     whose name matches (files and folders). Typing more restarts the search after a short pause (about 300 ms) and
     stops the old one at once.
   - The walk runs off the UI thread (Core, Qt Core only; the folder reading goes through the Platform layer as the file
     list does). Results come in while it runs, added in batches (not more than about 10 per second), and the list
     never jumps under the mouse: the cursor and the selection stay on their items.
   - It does **not** go into folder links (symlinks, junctions, mount points to other places): no loops, no walking the
     same files twice. Such links are still listed when their name matches. Hidden items follow the "Show hidden files"
     setting. Folders that cannot be read are skipped and counted.
   - The list gets a **"Folder"** / «Папка» column right after the name: the folder of the item relative to the folder
     where the search started ("Reports\2025"; the separator of the system). All the usual columns stay and sort as
     usual; the Folder column sorts too. Without the tick the Folder column is gone.
   - The tab shows a **lens** before its name while it shows search results (painted icon, not an emoji: the GDI font
     engine does not draw colour emoji). The address bar keeps the folder where the search started.
   - The pane status line while running: "Searching: 4,210 folders looked through, 18 found" / «Пошук: переглянуто
     4 210 папок, знайдено 18», with a spinner, and **"■ Stop"** / «■ Зупинити» in place of ↻ (Esc in the list stops too).
     When done: "Found 18 in 1,240 folders" / «Знайдено 18 у 1 240 папках». Stopped: "Search stopped: 18 found, 4,210
     folders looked through" / «Пошук зупинено: знайдено 18, переглянуто 4 210 папок». Folders that could not be read:
     add them by `docs/TEXTS.md` (for example "…, 3 folders could not be read"). Nothing found: the list shows "Nothing
     named “x” in “Documents” and its subfolders." / «Нічого не знайдено за «x» у «Документи» і підпапках.» Numbers and
     plurals through `QLocale` and `tr()` plural forms; English first (`docs/TEXTS.md`).
   - ↻ (and Ctrl+R) runs the search again.
   - Untick, or clear the field: the tab shows the folder again (the search stops). The tick **stays on for the tab**
     until the user unticks it (author, 2026-12-11), also when the user goes to another folder.
   - Field text and tick belong to the tab and live while DUO runs; they are **not** saved to `state.json` (a saved
     search is a later feature). After a restart the tab shows its folder.
4. **Working with the results**: the result list is a normal list.
   - Select (all ways of 023), Enter on a file opens it, Enter on a folder opens that folder in this tab (the search
     ends: the field is cleared, ← goes back to the folder where the search was, without the search).
   - **Double click on the Folder cell** opens that folder in a **new tab** next to this one, with the item selected and
     scrolled into view; the search tab stays as it is.
   - F5, F6, Delete, F2, Shift+F2, Ctrl+C/X/V, Copy as, drag and drop work on results from different folders. Copy and
     move put every item straight into the target folder by its name; conflicts go through the usual card. Check that
     the transfer queue and Ctrl+Z accept items from several source folders in one task; if they do not, make them,
     and say in the report what changed.
   - Items DUO itself deletes, moves or renames update their rows at once (as in a folder). Other changes on disk do not
     update the results (↻ does).
5. The mockup's English texts are the source texts; `duo_uk.ts` gets the Ukrainian ones of the mockup. Follow
   `docs/TEXTS.md`; list them in the report section "New and changed texts".
6. From `docs/POLISH.md`, ride along (same place: drops and opening files):
   - **Drop from Chrome's download list fails** (full description in POLISH.md). Find the cause, fix it, remove the item.
   - **"Opened 1 of 4 files…" gets "Подробиці"** listing the reasons, as transfers do. Remove the item.

## Out of scope
The filter menu, chips and "All filters" (task 036). Search inside files and any index (later, author). Saving a
search as a dynamic tab. Live updates of results from other programs' changes. Search in archives.

## Acceptance criteria
1. Core tests: name matching (part of a name, case folding with Ukrainian letters, NFC vs NFD names, `*` and `?`,
   extension included); the walk (finds in nested folders, does not follow a folder link that makes a loop, skips and
   counts an unreadable folder, hidden items by the setting, stop within 100 ms, restart on new text gives only the new
   results, folder relative path in the result).
2. A probe (or test with the real window) on a tree of 100,000 files in 10,000 folders: typing in a 100,000-item folder
   never blocks the UI for more than 50 ms per key; the search shows first results within 1 s, the UI never blocks for
   more than 50 ms while results come in; Stop works at once. Numbers in the report, per system that ran it.
3. Tests for: Enter/Esc/Ins/Ctrl+F in the field; the tick stays on after going to another folder; untick shows the
   folder; Folder column shown only with results; double click on a Folder cell opens a new tab with the item selected;
   F5 of two results from different folders copies both into the target; Delete of a result removes its row; Ctrl+Z.
4. The two POLISH items: cause named in the report, a test each, removed from `docs/POLISH.md`.
5. Screenshots (English, dark, `docs/WORKFLOW.md`): a folder with the filter, a running search, a finished search.
6. `duo_uk.ts` 0 unfinished, `tst_texts` passes.
7. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP". Read the logs
   before handing in the report.
8. `reports/035.md` with "New and changed texts".

## Manual checks for the author
1. Ctrl+F in a big folder, type a few letters: the list narrows at once; Esc clears.
2. Ins (or the tick), type a name you know is deep inside: results come in while it runs; ■ Stop stops it; untick shows
   the folder again.
3. Double click on the Folder cell of a result: a new tab opens with that file selected. F5 of a few results copies
   them to the other pane.
4. Drag a file you edited after downloading from Chrome's download list into a pane: it is copied.

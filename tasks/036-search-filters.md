# 036: Search part 2: filters by any column

Status: done (PR #119 with fix-1, accepted 2026-12-12)
Roadmap item: C8 Search (part 2 of 2).
Depends on: 035 (search row, search in subfolders, Folder column).
Branch: `task/036-search-filters`, new pull request.

## Goal
A "Filters ▾" button in the search row opens a menu with one row per column; each row opens its own options. Chosen
filters show as chips next to the field. They work in a folder and in search results alike. This is also the base of
the later disk cleanup ("over 1 GB", "modified over a year ago").
Source of truth for look and texts: the approved clickable mockup `docs/design/mockups/search.html` (scenes 3 and 5,
"Filters ▾", English switch). Where this file and the mockup differ, this file wins.

## Scope
1. **"Filters ▾"** / «Фільтри ▾» button after the "in subfolders" tick. With filters on it shows the count:
   "Filters (3) ▾" / «Фільтри (3) ▾».
2. **The menu** has one row per column the pane can show, in the column order: Name, Ext, Size, Modified, Created,
   Accessed, Attributes, and Folder in search results. A column that is not shown in the pane now is still listed, with
   a grey "(not shown)" / «(не видно)». A column added later gets its row by itself (the menu is built from the column
   list, not written out by hand).
   - Each row: the column name, its current filter value in the accent colour (right aligned, cut with … when long), a
     ✕ that removes this filter (only when set), and ›.
   - Pointing at a row (or Right arrow / Enter on it) opens its options to the right; when there is no room, to the
     left. Keyboard: Up/Down in the menu, Right opens, Left goes back, Space ticks, Esc closes one level.
   - Under a line: "Clear all filters" / «Скинути всі фільтри» when any filter is set.
3. **Options per kind of column** (the result list updates at once on each change):
   - **Name**: two fields. "Contains (same as the search field):" is the search field itself (one text, changes in
     either place show in both). "Does not contain:" leaves out names with that text (same matching rules as 035,
     wildcards too).
   - **Ext, Folder** (lists): check boxes, several can be ticked, each with the count of items it would show; sorted by
     name. More than 8 entries: a field "Find in the list" / «Знайти в списку» on top. Under the list, in one row:
     "all" / «усі» and "none" / «жодного».
   - **Attributes**: the same list kind. Windows: hidden, read-only, system. Linux and macOS: hidden, read-only. An item
     passes when it has any ticked attribute.
   - **Size**: ready groups with no gaps, check boxes with counts, several can be ticked: empty (0 B), under 100 KB,
     100 KB – 1 MB, 1 – 100 MB, 100 MB – 1 GB, over 1 GB (1 KB = 1024 B, as the Size column shows). Then "Or your own
     range:" / «Або свій діапазон:» with "from" and "to" fields, each with a unit B / KB / MB / GB (default MB); any
     number, comma or dot; either end may stay empty; both ends included. Groups and range together: an item must pass
     both. A size filter shows files only (folders have no size in the list).
   - **Modified, Created, Accessed**: groups by calendar days in local time: today, yesterday, 2–7 days ago, 8–30 days
     ago, 1–12 months ago (31–365 days), over a year ago; then "Or your own range:" with two date fields "from" / "to"
     (both days included). A file system that has no creation or access time: those items do not pass a filter on it.
   - A "Clear" / «Очистити» link under Size and date options when set (lists have "none" instead).
4. **Chips** next to the field, after the button: "Size: over 1 MB ✕" in the mockup style. Text by `docs/TEXTS.md`:
   - Ticked neighbouring size groups merge into one range ("100 KB – 1 MB" + "1 – 100 MB" → "100 KB – 100 MB"; up to
     the top group → "over 100 KB"). Date groups are listed in their order. Own range: "from 900 KB", "up to 20 MB",
     "1 MB – 20 MB", dates in the system short format.
   - A long chip is cut with … and shows the whole text as a tooltip. ✕ removes the filter.
   - **Overflow like the tabs** (author): chips that do not fit are hidden whole, never cut in half, and then a ⌃⌄
     "All filters" button (the painted double chevron of the tabs) appears at the end of the row; it lists every chip
     with its ✕. When everything fits, the button is not shown. At 780 px window width with 5 filters the row stays one
     line.
5. Filters belong to the tab, stay when the user goes to another folder (the status line "Showing 3 of 120" tells that
   the list is narrowed), are not saved to `state.json` (as 035). They narrow the folder list and the search results the
   same way; list counts are taken from the current list before that column's own filter.
6. Speed: a filter change on 100,000 items updates the list without blocking the UI for more than 50 ms.
7. English texts of the mockup first, Ukrainian in `duo_uk.ts`; "New and changed texts" in the report.
8. **Ride along from the 035 review** (same place):
   - **Results stay per tab.** Switching to another tab and back must not search again: the tab keeps its result
     list, cursor, selection and scroll (and a search still running keeps running) while DUO runs. Only ↻, new text or
     the tick start a new walk. A test that switches away and back and checks no new walk started.
   - **Do not walk into another file system on macOS and Linux**: a folder whose device id (`st_dev`) differs from the
     start folder's (a mount point, `/proc`, a network share) is listed but not entered, as Windows already does with
     mount points. A test with a fake second device if possible, otherwise say how it was checked.
   - The icon view marks the matched part of the name too, as the table does.

## Out of scope
Several own ranges for one column (author agreed one range plus groups is enough). Saving filters. Filters on
tags/comments (later). Disk cleanup view.

## Acceptance criteria
1. Core tests for each kind: name contains/does not contain (synced with the field), lists with several ticks, size
   groups at their edges (0, 102399/102400 B, 1 MB, 1 GB), own size range with units and comma, groups + range,
   folders out with a size filter, date groups at midnight edges and over a year, own date range inclusive, attributes
   per system, missing creation time, counts per entry.
2. Tests for chips text (merged size groups, own ranges in English and Ukrainian), overflow (hidden whole, ⌃⌄ shown only
   then, its list removes a filter), "Filters (N)", ✕ on menu rows, Clear all, menu keyboard.
3. Probe numbers for item 6, per system that ran it.
4. Screenshots (English, dark): the menu with the Size options open; chips; the ⌃⌄ list at 780 px.
5. `duo_uk.ts` 0 unfinished, `tst_texts` passes; CI green on Windows, Linux and macOS (0 " error:", 0 "warning:",
   0 "not ok", true reasons for "# SKIP"); logs read before the report.
6. Item 8: the tests named there pass; the report says how the mount point rule was checked.
7. `reports/036.md` with "New and changed texts".

## Manual checks for the author
1. Search a folder with many file types, open Filters: tick two extensions, a size group and "1–12 months ago"; the chips
   and the count on the button match the list.
2. Size "from 900 KB": the list starts at 900 KB.
3. Make the window narrow: chips hide whole, ⌃⌄ lists all of them, ✕ there removes one.

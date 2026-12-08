# 018-fix-2: two-line rows (name, path below) and path shortening

Status: todo
Fixes: task 018 (PR #46), after 018-fix-1. Push to the same branch `task/018-history-journal`; no new pull request.

## Decisions (author, 2026-12-08, after the manual check of 018)
1. In the **history journal** popup and in the **"All tabs"** list, each row has **two lines**: the folder name on the first line, the path below it in a smaller grey text (like the Start menu). Not "name path" on one line.
2. A long path is shortened by keeping the **root and the last folders**: `C:\…\Projects\DUO\src`, not `C:\Users\…\DUO\src` (the middle elision of 016/018 drops folders near the end too). Explained by the author: the start after the drive and the last folders are what you recognise.
3. Later, the global interface density (inventory: "компактно / звичайно / просторо", task C10) will switch these lists back to **one line in the compact density**. No separate setting for these lists. Not in this task: there is no density setting yet.

## Scope
1. **Row look** (`NamePathDelegate`, shared by both lists):
   - line 1: the folder name, the normal list font (bold for the active tab in "All tabs", as now); elided at the right end only if a single name is wider than the row;
   - line 2: the display path in the placeholder (grey) colour, about 1 pt smaller than line 1;
   - row height: the two lines plus the usual padding; selection, hover, the active-tab mark and the grey "opened behind" dot (016-fix-2) work as now and are centred on the row;
   - the popup keeps its height rule in **rows** of the new height, at most about 12 rows (was 20 one-line rows), so the popup is not taller than before.
2. **The list under the address while typing** (018 Typing mode): the same two-line rows.
3. **Path shortening** (a Core function, with tests, so it is the same everywhere it is used):
   - keep the root (`C:\`, `\\server\share\`, `/`), then `…`, then as many **last** folders as fit; the folder of the row itself is the last part;
   - never cut inside a folder name unless even `root…\last` does not fit; then the last name is elided at its end;
   - native separators;
   - the full path stays in the tooltip.
   Use it for line 2 in both lists and in the Typing list. The tab tooltips and the address field do not change.
4. Speed stays: opening the journal with 1,000 entries under 50 ms, each key under 16 ms (018 probe); the "All tabs" list as in 016.
5. Nothing else changes.

## Acceptance criteria
1. Core tests for the shortening: Windows drive path, UNC, Unix path, a path that fits (unchanged), only `root…\last` fits, a very long last name, NFC names, both separators in, native out.
2. `DUO_HISTORY_PROBE` with 1,000 entries: open under 50 ms, per key under 16 ms (numbers in the report).
3. `click-probe` history and "All tabs" cases still pass (the rows are taller: the probe finds the rows by the view, not by fixed offsets).
4. Screenshots (Ukrainian UI): the journal, "All tabs" with more than 10 tabs, the Typing list; one row with a long path shortened as `C:\…\last folders`.
5. CI green on Windows, Linux and macOS, no "not ok" line, 0 warnings.

## Manual checks for the author
1. Open ▾ (history) and the "All tabs" list: the name on top, the grey path under it.
2. Make the window narrow: a long path shows as `C:\…\` and the last folders; hover shows the full path.

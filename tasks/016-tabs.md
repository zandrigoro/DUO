# 016: Tabs in both panes

Status: done (PR #36, fixes in PR #38 and PR #40, accepted 2026-12-07)
Roadmap item: C5 (Tabs), first part. Saving the workspace to disk (tabs and closed tabs restored after a restart) is the next task. Pinned tabs, tab colours, tab sets and several workspaces are Wave 2.
Depends on: 015 (PR #34)

## Goal
Each pane has a row of tabs. The user opens, closes, switches and reopens tabs, duplicates a tab to the other pane, and opens any folder in a new tab with Ctrl+click or the middle button (list, tree, address segments and their drop-downs). Many tabs never push anything out of the window: the row scrolls and "All tabs" ▾ lists them with a search. Tabs live in Core (the workspace model of 006); the window only shows them. Speed, live resize and startup stay as measured in 008-015.

## Context
- SPEC section 5, pane row 2: "Вкладки: один рядок, прокрутка, ▾ «Усі вкладки»."
- From the author's feature inventory (quoted, these are the rules):
  - "Tabs in two panes: separate tabs in the left and right pane." "**Overflow: a tab is not narrower than ~100 px; the ones that do not fit scroll with the wheel (fading at the edges), and the ▾ 'All tabs' button at the right end of the row opens a list with a search.**" (Optional wrapping into up to three rows: later, with settings.)
  - "New, close, restore closed: **Ctrl+N, Ctrl+W, Ctrl+Shift+T**." "Keep the closed-tab history between runs" (next task; here: in memory).
  - "**Duplicate to the other pane**: a copy of the tab in the opposite pane."
  - Tree, address segments and drop-downs: "**Ctrl+click and the middle button open a new tab (always new)**, even if that folder is already open." DECISIONS 2026-12-05: several tabs with the same path are allowed. DECISIONS 2026-12-07: a middle click does nothing until C5, then a new tab; a programmed double-click (two same-time presses) must still open in the current tab.
  - "Navigation always in the current tab" (C4, done).
  - Tab target type is shown by its icon (folder: no badge). Pinned tabs, colours: Wave 2.
- Core has `Workspace` → `PaneState` → `TabSet` → tabs; `WindowLayoutState::setActiveTabIndex` (012, test only until now); `TabHistory` per tab; tree state per pane (012); watching follows the active tab (015).
- Hotkeys by physical key (013 key table): N, W, T must work in the Ukrainian layout.

## Scope
1. **Core**:
   - Pane operations: `newTab()` (a new tab after the active one, same folder as the active tab, becomes active), `openInNewTab(target, activate)` (after the active one; Ctrl+click and middle click do **not** activate it, as in browsers; Ctrl+Shift+click does), `closeTab(i)` (the last tab of a pane cannot be closed: it stays, nothing happens), `activateTab(i)`, `moveTab(from, to)` (for the keyboard below), `duplicateToOtherPane(i)` (a copy with its folder, view state and history goes after the active tab of the other pane and becomes active there; the other pane becomes active), `reopenClosedTab()` (the last closed tab of this pane comes back at its old index with its history; a stack of at least 20 per pane, in memory in this task).
   - Each tab keeps its own history, view state (sort, columns, view mode), scroll position and focused row; switching tabs restores them.
   - Change notifications: one per real change; tab switching costs no re-read when the folder was read recently (keep the last listing of each tab, or re-read by difference with 015's merge: choose and say which), with the 015 watcher moving to the active tab.
2. **App**:
   - Tab row (row 2): one row, each tab shows the folder name (drive "C:" for a root) and a × on hover and on the active tab; tooltip: full path. Width: fits the name between about 100 px and about 220 px (elided in the middle beyond). The active tab is clearly marked (as the active pane accent of 007).
   - Overflow: tabs do not shrink below ~100 px; the row scrolls with the mouse wheel and shows a fade at the edge that has hidden tabs; the active tab is scrolled into view when it changes. ▾ "All tabs" at the right end of the row (always there, also with few tabs, so the row does not jump): a popup list of this pane's tabs (name and path), a search field when more than 10 (same rule and look as the 014 drop-down), ↑ ↓ Enter Esc, the active tab marked.
   - A click activates; middle click on a tab closes it; double-click on the empty part of the row: new tab. A context menu on a tab: "New tab", "Duplicate to other pane", "Close", "Close other tabs", "Reopen closed tab" (only the items that can act: hidden, not greyed).
   - Keys (013 key table, physical keys): Ctrl+N new tab, Ctrl+W close, Ctrl+Shift+T reopen, Ctrl+Tab / Ctrl+Shift+Tab next / previous tab of the active pane, Ctrl+1…Ctrl+9 tab by number (9 = last).
   - Ctrl+click and middle click on a folder in the list (table and icons), the tree, an address segment and a drop-down item: a new tab in the background; Ctrl+Shift+click: a new active tab. The 013-fix-1 same-time double-click keeps opening in the current tab; a middle button double-click opens one new tab, not two.
   - Texts through `tr()`, Ukrainian in `duo_uk.ts` with no unfinished entries.
3. **Tests** (Core): new, close, last tab not closable, activate, move, reopen at the old index with history, reopen stack order and limit, duplicate to the other pane (copy is independent: navigating one does not move the other), open in new tab active and inactive, per-tab view state and focus restored on switch, one notification per real change, the watcher and the tree follow the active tab after a switch (one follow).
4. **Probes**: 50 tabs in one pane (a start option such as `--tabs N` for probes): switching between two tabs of the 101,000 folder and a small folder: time to painted and longest stall (limit 50 ms); resize-probe `--steps 10` with 20 tabs per pane and the tree shown: 0 mismatched, frames as `main` the same day; startup-probe warm median as `main` the same day.
5. Keep everything from 005-015.

## Out of scope
Saving tabs and closed tabs to disk, restore after restart (next task); pinned tabs, colours, tab sets, workspaces; tab drag and drop (C7); wrapping the tab row into several rows; file, application and URL tabs; search and collection tabs.

## Acceptance criteria
1. Tabs and their state live in Core; the row only shows them (review).
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals and **no "not ok" line** (if a hosted macOS runner is not available, say so; Windows and Linux must be green); 0 warnings.
3. Screenshots (Ukrainian UI): a few tabs in both panes; many tabs with the scrolled row and its fade; the "All tabs" list with a typed filter; the tab context menu.
4. Probe numbers of Scope 4 in the report, within the limits.
5. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Press Ctrl+N a few times (also with the Ukrainian layout): new tabs appear. Ctrl+W closes the active one; Ctrl+Shift+T brings it back where it was, with its Back history.
2. Middle-click a folder in the list, in the tree and in the address: a new tab opens behind; Ctrl+Shift+click opens it in front. Your programmed double-click button still opens the folder in the same tab.
3. Right-click a tab, "Duplicate to other pane": the same folder opens in a new tab on the other side.
4. Open about 30 tabs: the row scrolls with the wheel; ▾ at the right shows all tabs, type a few letters to find one.

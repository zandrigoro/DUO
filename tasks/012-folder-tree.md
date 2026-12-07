# 012: Base folder tree in each pane

Status: done (PR #26, accepted 2026-12-06)
Roadmap item: C3 (Qt), last part (base tree). Tree buttons, filter, context menu, drag and drop, change watching, servers and clouds come in later tasks.
Depends on: 011 (PR #24)

## Goal
Each pane can show a folder tree to the left of its list (toggle ☷). The tree shows folders only, reads them lazily in the background, follows the pane's current folder, and a click opens a folder in the pane's current tab. Tree state lives in Core per pane; the window only shows it. Speed, live resize and startup stay as measured in 008-011.

## Context
- SPEC section 5 "Панель, зверху вниз": row 3 "Навігація: ☷ ← → ↑ [адреса ▾] ★ 🔍", row 5 "Тіло: дерево (за перемикачем ☷) і список із колонками". "Три незалежні перемикачі: ☷ дерево, 🔍 пошук, «Перегляд». Стан кожної панелі запам’ятовується в робочому просторі."
- From the author's feature inventory, "Дерево каталогів" (quoted, these are the rules; numbers as in the inventory):
  - (1) "Keep: **folders only, lazy reading**, **following the current folder without collapsing the other branches**, **scrolling into view**, **auto width (up to a third of the pane)** and **horizontal scrolling**, **a link mark (↪) without entering loops**, font and density from the global UI density."
  - (2) "Tree roots are the same as 'Places': drives, servers and clouds (one list); on macOS and Linux instead of drive letters '/' (root) and mounted volumes; bookmarks, tab sets and collections are not shown in the tree."
  - (3) "The first root is the user's **Home folder** (on Windows also **Desktop, Documents, Downloads**)."
  - (4) "A click opens in the **current tab of this pane**; Ctrl+click and the middle button open a new tab (always new)." (New tab: later, with C5 tabs.)
  - (5) "Keyboard: **↑ ↓ move the selection without navigating, → expands, ← collapses or goes up to the parent node, Enter navigates**, * on the numeric keypad expands the whole branch." (* : later, with the ＋ button and its Stop.)
  - (7) "The path to the current folder is highlighted with a **soft background**, always, without a setting."
  - (9) "Tree state **per pane, not per tab**: shown, width and expanded branches are shared by all tabs of the pane and saved in the workspace; switching tabs does not hide the tree."
  - (10) "On tabs that are not folders: for search, collection and an unavailable target the tree stays as it is, without jumps."
  - Old code (reference only, do not port): lazy node "…" while reading, children added in steps of 64.
  - Tests named by the inventory: "a folder with 10,000 subfolders (reading, scrolling, memory), expanding a deep branch without a freeze, state per pane when switching tabs".
- `PaneWidget` already has placeholders `m_tree` (body, left) and `m_navigation` (row 3). Hidden folders follow `ListSettings::showHidden()` (008).
- `docs/DECISIONS.md`: unavailable actions hidden, not greyed; the placeholder fonts of 005-fix-2.
- **Known problem from 011**: the windows11 style draws some marks as glyphs of "Segoe Fluent Icons", and DUO's empty placeholder font of that family (005-fix-2) makes them invisible (the 011 column menu draws its own tick). The tree's expand arrows may be hit too. See Scope 4.

## Scope
1. **Core**:
   - A tree model of folder nodes (Qt Core only, e.g. `QAbstractItemModel` in Core like `FileListModel`). Roots in this order: Home; on Windows then Desktop, Documents, Downloads (from the Platform layer's known folders, skipped when missing); then the volumes from `VolumeProvider` (Windows: drive letters; macOS and Linux: "/" and mounted volumes). Servers and clouds: later (not shown, no empty group).
   - Lazy: a node's children are read only when it is expanded, on a worker thread through the existing folder source / Platform lister, folders only, sorted like folders in the list (natural order, locale collation). Hidden folders follow `ListSettings::showHidden()` (a change re-filters the loaded nodes). While reading, the node shows one child "…" (text through `tr()` in the App). An unreadable folder shows no children and no error dialog.
   - A node has an expand arrow until its read shows it has no subfolders.
   - Links (symlink, junction): marked (the App draws "↪"); expanding one is allowed, but the tree never follows a link into one of its own ancestors (no loops).
   - Tree state **per pane** in Core (next to the pane's layout state): shown or hidden, width (0 = automatic), expanded nodes (by path), selected node. Shared by all tabs of the pane; switching tabs keeps it. Saved and restored with the workspace where the workspace is saved today (if nothing is saved yet, in memory, and say so in the report).
   - **Follow the current folder**: when the pane's active tab shows a folder (on start, after a tree click, on tab switch), the tree expands the path to it (reading the needed levels), selects it and asks the view to scroll it into view; other branches stay as they are. When the active tab shows no folder, the tree does not change.
   - The nodes on the path from the root to the current folder are marked "on current path" (for the soft background).
   - Navigation: "open this node in the pane's current tab" goes through the existing `Tab::navigate` and the pane's list follows as now.
2. **App**:
   - Toggle button ☷ at the left end of the pane's navigation row (row 3; the rest of the row stays a placeholder until C4). Tooltip "Show folder tree" / "Hide folder tree" (what pressing it will do). Off by default.
   - The tree to the left of the list, in a splitter. Automatic width: fits the shown names, at most a third of the pane, at least about 120 px; a user drag sets the width (kept in Core). Long names: horizontal scroll bar, no eliding.
   - Soft background on the nodes of the current path (from the palette, readable in light and dark theme); the current folder node selected.
   - Mouse: a click on a node opens it in the current tab of this pane. Keyboard as in Context (5) without *. A click or focus in the tree makes the pane active.
   - Texts through `tr()`: "Home", "Desktop", "Documents", "Downloads" (Ukrainian: "Домашня папка", "Робочий стіл", "Документи", "Завантаження"), the tooltips, "…".
3. **Tests** (Core): root order on each OS family (fake providers); lazy read: children read only on expand, folders only, sorted, hidden filtered and re-filtered; "…" while reading; following a folder 30 levels deep expands only that path and keeps other expanded branches; the current path marks; state shared by tabs of one pane and separate between panes; a link back to an ancestor is not followed; navigation from a node changes the current tab's folder once.
4. **Expand arrows on Windows 11**: check whether the windows11 style's tree arrows are visible with the 005-fix-2 placeholder fonts. If not, prefer one general fix for all style glyphs (e.g. make the placeholder font match only the exact Thin request Qt's title-bar code makes, so the style's own requests use the real system font) **only if** the 005-fix-2 checks stay as before (no black first maximize in 80 maximizes, warm start median unchanged). If that is not possible, draw the tree arrows yourself (as the 011 menu tick) and say so. Report what you tried.
5. **Probes**:
   - A folder with **10,000 subfolders**: expand it in the tree: time from click to children shown, longest UI stall while reading (limit 50 ms), memory added; scroll the tree 5 s with Page Down: frames over 16 / 33 ms (limits as the list in 008).
   - Follow a folder **30 levels deep** (start with `--left <deep path>` and the tree shown): no UI stall over 50 ms.
   - resize-probe `--steps 10` with the tree shown in both panes, 202 objects: 0 mismatched, frames as in 011 (compare with `main` measured the same day).
   - startup-probe warm median: tree hidden must stay as `main` the same day; also give the number with the tree shown (a start option like `--tree` for probes, not in the UI).
6. Keep everything from 005-011.

## Out of scope
Tree buttons ＋ − ◎ "Collapse others" and "Filter"; * on the numeric keypad; context menu; Ctrl+click and middle click (new tab, with C5); drag and drop; watching the file system for changes (the tree re-reads a node only when it is expanded again); servers, network drives and clouds; folder colours; pinned branches; the address bar and back/forward (C4).

## Acceptance criteria
1. Tree state and nodes live in Core; the view only shows them (review). No OS calls outside the Platform layer.
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals in the log; 0 warnings.
3. Screenshots (Ukrainian UI): the tree shown in both panes with Home first and the drives / volumes; a deep current folder expanded and selected with the soft path background; the "…" node while reading the 10,000-subfolder folder.
4. The expand arrows are visible on Windows 11; Scope 4 result in the report, with the 005-fix-2 numbers if the placeholder fonts were changed.
5. Probe numbers of Scope 5 in the report, within the limits.
6. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Press ☷ in the left pane: the tree appears to the left of the list, first "Домашня папка", then Desktop, Documents, Downloads, then the drives. Press ☷ again: it hides.
2. In the tree, click a folder a few levels deep: the list shows it, the folder is selected in the tree and the path to it has a light background. Other open branches stay open.
3. With the keyboard: ↑ ↓ move without opening, → opens a branch, ← closes it or goes to the parent, Enter opens the folder in the list.
4. Drag the border between the tree and the list: the tree width changes; resize the window: no lag, as before.

# 013: Basic navigation: open folders, back / forward / up, editable address

Status: done (PR #30, accepted 2026-12-07)
Roadmap item: C4 (Navigation), first part. Address segments with folder drop-downs, the history journal ▾, refresh (Ctrl+R, watching) and vanished-folder recovery come in later tasks.
Depends on: 012 (PR #26)

## Goal
The user can move around folders in each pane: open a folder from the list, go back, forward and up, and type a path. All of it goes through the active tab's history in Core ("navigation always in the current tab"); the window only shows it and passes actions on. The folder tree (012) follows as it already does. Speed, live resize and startup stay as measured in 008-012.

## Context
- SPEC section 5, pane row 3: "Навігація: ☷ ← → ↑ [адреса ▾] ★ 🔍". In this task: ← → ↑ and the address field; ☷ exists (012); ▾ (history journal), ★ (bookmarks) and 🔍 (search) are later and are not shown (no empty or greyed buttons: DECISIONS "unavailable actions hidden").
- From the author's feature inventory (quoted, these are the rules):
  - Back, forward, up: "Alt+←, Alt+→, Backspace. **History of moves is per tab** and is not kept between runs. **Visible buttons ← → ↑ next to the address bar and the mouse side buttons**; **right-click on ← shows the list of previous places of this tab**. (From inside an archive 'Back' first leaves the archive: later, archives.) **Backspace does nothing while the cursor is in an input field.**"
  - Address bar: "Editing the address (**Ctrl+L**) ... path segments are clickable, each has a drop-down of the folders of that level" (segments and drop-downs: next task). "For search tabs and collections a caption is shown instead of the path ('Пошук: *.docx у D:\\Робота')" (later, with those tabs).
  - Tree (012): "a click opens in the current tab of this pane"; the list works the same way.
- Core already has `TabHistory` (back / forward, memory only) and `Tab::navigate`; 012 added `WindowLayoutState::navigateActiveTab(side, target)`. `PaneList` re-reads when the active tab's folder changes; `PaneTree` follows.
- CLAUDE.md: hotkeys bind to **physical keys** so they work in the Ukrainian layout (Ctrl+L must work when the layout is Ukrainian, where that key types "д").
- Opening a **file** (Enter or double-click on a file) needs the default-app launcher of the Platform layer, which is still a stub: **not in this task** (nothing happens on a file; no message).

## Scope
1. **Core**:
   - Per pane operations (on the active tab): `openItem(row)` for a folder row of the list (navigates into it; a file does nothing), `goBack()`, `goForward()`, `goUp()` (parent folder; at a drive or file-system root: nothing), `goToHistoryEntry(n)` (jump to the n-th previous place), `canGoBack/Forward/Up` and the list of previous places (newest first, display path of each). All through the tab's `TabHistory`; one change notification per real move, none on a no-op.
   - **Selection after going back or up**: the folder you came out of is selected (and current) in the list after the read, so Backspace twice and Enter brings you back where you were. After going into a folder the first row is current.
   - **Address input**: `navigateToTypedPath(text)`: trims spaces and quotes, accepts both separators, `~` for home, environment-variable forms only if trivially available in Qt (otherwise not), relative paths against the current folder, case per the disk's rules. An existing folder: navigate. A path to an existing **file**: navigate to its folder and select the file. Anything else: return an error result, history unchanged (the App shows it).
   - Paths compared in normalized Unicode with the existing comparer; no hard-coded separators.
2. **App**:
   - Navigation row (row 3, after ☷): buttons ← → ↑, then the address field filling the rest. ← → ↑ stay in place and are **disabled** (greyed) when not available, so the address field never jumps; this is the one exception to "hidden, not greyed" (manager proposal, the author confirms after the manual check). Tooltips: "Back (Alt+←)", "Forward (Alt+→)", "Up (Backspace)" with the real shortcut text.
   - Right-click on ←: a menu with the previous places of this tab (newest first, at most 20, path elided in the middle); a click goes there.
   - Mouse side buttons (XButton1 / XButton2) over the pane: back / forward.
   - List: Enter or double-click on a folder opens it in the current tab (table and icon view). Backspace: up. Alt+← / Alt+→: back / forward. These work while the list or tree has focus, not while a text field has focus.
   - Address field: shows the current folder's full path (native separators). Ctrl+L (physical key, works in the Ukrainian layout) or a click puts it in edit mode with the whole text selected; Enter goes there; Esc restores the path and gives focus back to the list. A wrong path: the field stays in edit mode, a short message under or in the field ("Folder not found" / "Папку не знайдено") that disappears on the next key, no dialog.
   - Shortcuts by physical key: put them in one small table in the App (key, modifiers, action) so the command catalog of C10 can take them over; no other menu or hotkey changes.
   - Texts through `tr()`, Ukrainian in `duo_uk.ts` with no unfinished entries.
3. **Tests** (Core): into a folder and out (back, forward, up), one notification each, none on a no-op; up at a root does nothing; the selected row after back / up is the folder you came from; history list order and jump; typed paths: existing folder, file (folder + selection), relative, `~`, quotes and spaces, wrong path (error, history unchanged), case on a case-insensitive disk (Windows) and case-sensitive (Linux); the tree follows after each move (one follow, as 012).
4. **Probes**: list-probe (100k folder, table) within 008 limits after navigating into it from its parent with Enter (start option or probe step: your choice; say which); resize-probe `--steps 10` with the tree shown, 202 objects: 0 mismatched, frames as 012-fix-1 (compare with `main` the same day); startup-probe warm median as `main` the same day.
5. Keep everything from 005-012.

## Out of scope
Address segments and their folder drop-downs (next task); history journal ▾ (kept between runs); bookmarks ★; search 🔍; refresh Ctrl+R / F5 and watching; vanished-folder recovery; opening files; new tab by Ctrl+click or middle click (C5); archives; captions for search and collection tabs.

## Acceptance criteria
1. Navigation state lives in Core (the tab's history); the window only shows it (review). No OS calls outside the Platform layer.
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals in the log and **no "not ok" line**; 0 warnings.
3. Screenshots (Ukrainian UI): the navigation row with ← → ↑ and the address; the right-click history menu on ←; a wrong typed path with its message.
4. Ctrl+L works with the Ukrainian keyboard layout active (say how it was checked).
5. Probe numbers of Scope 4 in the report.
6. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Double-click a folder in the list: it opens, and the tree shows it. Press Backspace: you are back, and the folder you were in is selected. Press Enter: you are in it again.
2. Press ← and → (buttons and Alt+← / Alt+→, and the side buttons of the mouse if it has them): you move back and forward.
3. Right-click ←: a list of places you visited; click one.
4. With the Ukrainian keyboard layout on, press Ctrl+L, type a path such as `C:\Windows` and press Enter: the folder opens. Type a wrong path: you see "Папку не знайдено" and nothing else changes.

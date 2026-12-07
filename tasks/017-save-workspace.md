# 017: Save the workspace and settings; restore after restart

Status: done pending fix 017-fix-1 (PR #42: Linux and macOS build red)
Roadmap item: C5 (Tabs), second part ("restore after restart"), and the base of C10 (flat settings saved to disk). The history journal ▾ (C4) comes after this task.
Depends on: 016 (PR #36)

## Goal
When DUO starts again, everything is as the user left it: the window, the pane mode, both panes with all their tabs, each tab's folder and view, the tree, and the closed-tab history. The few settings that exist (show hidden files) are kept too. Saving is safe (never a half-written file), quiet and fast; a broken file never stops DUO from starting. State lives in Core; the file format is Core's; the window only shows it. Startup stays as measured in 005-016.

## Context
- From the author's feature inventory (quoted, these are the rules):
  - "Restore after restart: **workspaces, tabs and view come back as they were**. Mandatory."
  - "New, close, restore closed (Ctrl+N, Ctrl+W, Ctrl+Shift+T): **keep the closed-tab history between runs**."
  - Back / forward: "the history of moves is per tab and **is not kept between runs**."
  - Tree (012): "shown, width and expanded branches are shared by all tabs of the pane and **saved in the workspace**."
  - SPEC section 5: "Стан кожної панелі запам'ятовується в робочому просторі."
  - Settings: "flat settings" (C10); now only `ListSettings::showHidden`.
- 006: `model_json.h` already turns the workspace model into JSON and back (tabs of every kind, view state, tree state of 012). 016: `PaneState::closedTabs` is not serialized yet; each tab's view state holds `focusedName` and `scrollOffset`.
- 005-fix-2: the black first maximize and the font warm-up; DECISIONS: minimum window 780x560, default 1100x800; the pane mode is only what the user chose.
- CLAUDE.md: "Do not enable anything without the user knowing (telemetry, network calls, auto-update)." Saving local state to the app's data folder is expected behaviour of a file manager; no network.

## Scope
1. **Core**:
   - A `StateStore` that saves and loads one JSON document: the workspace (both panes, tabs with their target, view state incl. focused name and scroll, active tab, tree state, closed-tab stacks), the window layout state (pane mode, active pane, split ratio), the window geometry (normal position and size, maximized or not, screen), and the settings (`showHidden`). A `version` field; unknown fields are ignored and kept no further; missing fields get defaults.
   - **Not saved**: back / forward history of tabs (inventory rule), listings, anything about remote places.
   - Location: the per-user app data folder from the Platform layer (`QStandardPaths::AppDataLocation` behind an interface is fine), file `state.json`. A start option `--state <file>` for tests and probes (and `--no-state` for a clean start without reading or writing).
   - **Safe writes**: write to a temporary file and replace (`QSaveFile`), on a worker thread; saving is **debounced** (for example 1 s after the last change, at most every 5 s while changes keep coming) and done once more on a normal exit. A crash loses at most the last few seconds.
   - **Broken or unreadable file**: rename it to `state.json.broken-<date>` and start with the defaults; the window status bar says once "Не вдалося прочитати збережений стан; почато з типового" (no dialog). A newer `version` than DUO knows: read what is known, do not overwrite until the user changes something (then write the current version).
   - **Restore rules**: a tab whose folder no longer exists is restored with that path and handled as 015 handles a vanished folder (nearest existing parent, with the notice) when the tab is first shown; a tab on a drive that is not there shows "Диск недоступний" (015) and waits. Only the active tab of each pane is read at start; the other tabs are read when first shown (no start cost per tab).
   - The window geometry is applied only if it fits on a currently connected screen (else default size centred on the primary screen); never smaller than the 780x560 minimum.
2. **App**:
   - Restore the window before it is first shown (position, size, maximized), keeping the 005-fix-2 rules (no black first maximize: check it with a restored maximized window).
   - Save on: tab, pane, view, tree, settings and window changes (Core notifications; resize and move only after the drag ends or debounced).
   - The status-bar message for a broken file. Texts through `tr()`, Ukrainian with no unfinished entries.
3. **Tests** (Core): round trip of a full state (two panes, several tabs of every kind, view states, tree, closed stacks, settings, geometry); back / forward history not saved; missing fields → defaults; unknown fields ignored; broken JSON → renamed file + defaults + one message; newer version not overwritten until a change; debounce (many changes → few writes; last change always written on exit); temporary file never left behind on success; restore of a tab whose folder vanished and of a missing drive; geometry off-screen → default.
4. **Probes**: startup-probe warm median with a saved state of 2 x 20 tabs (one of them the 101,000 folder, not active) vs `--no-state` vs `main` the same day (limit: within 20 ms of `main`); restored maximized window: 0 black first frames in 40 starts (the 005-fix-2 check); time of one save of that state (on the worker thread) and the longest UI stall while saving (limit 16 ms).
5. Keep everything from 005-016.

## Out of scope
Several workspaces, tab sets, pinned tabs (Wave 2); history journal ▾ (next); a settings window; import / export; portable mode; single instance; syncing between computers.

## Acceptance criteria
1. The state and its format live in Core; the window only applies and reports it (review). No network calls.
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals and **no "not ok" line** (if a hosted macOS runner is not available, say so; Windows and Linux must be green); 0 warnings.
3. Probe numbers of Scope 4 in the report, within the limits.
4. The report names the real file path on each OS and shows a short example of `state.json`.
5. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Open several tabs in both panes, change the view in one (icons), show the tree in one pane, close a tab. Close DUO and start it again: everything is back, and Ctrl+Shift+T still brings back the closed tab.
2. Maximize the window, close DUO, start it: it opens maximized, without a black flash.
3. Delete a folder that is open in a background tab while DUO is closed, then start DUO and click that tab: it goes to the parent and says so.

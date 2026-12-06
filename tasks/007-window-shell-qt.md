# 007: Window shell on Qt: two panes, three modes, swap, themes

Status: done (with fixes 007-fix-1 and 007-fix-2, PR #11)
Roadmap item: C2 (Qt)
Depends on: 006 (PR #9)

## Goal
The main window layout from SPEC section 5 with **placeholder content**, now on Qt Widgets: top bar, action bar, two panes, status bar; pane modes (side by side, stacked, one) chosen **only by the user**; swap; Light/Dark/System themes. Mode, active pane and theme live in Core; the window only shows them.

This is a **port of the ideas of task 003** (Avalonia, closed PR #3; see `tasks/003-window-shell.md`, `tasks/003-fix-1-window-resize.md` and `reports/003.md`), with the author's later decisions applied. Port the design, not the code.

## Context
- SPEC section 5 (window and pane layout), section 4 principle 1 (state in Core), `docs/DECISIONS.md`: minimum window 780x560; **no automatic pane mode switch by window size**; Windows placeholder Thin fonts (never request `QFont::Thin` for Segoe UI / Segoe Fluent Icons / Segoe MDL2 Assets).
- Window, top to bottom: (1) top bar: "Menu", "Search commands", workspace button (shows the workspace name), cycling pane-mode button, separate "Swap" button, "Settings" button at the right edge; (2) one action bar for the whole window (acts on the active pane), top only; (3) two panes; (4) window status bar (22 px): message left, "Transfers" right. (The skeleton from 005 already has this shape.)
- Pane, top to bottom: (1) "Places | Mine" header; (2) tab row; (3) navigation row; (4) body: tree (left) + list; (5) pane status bar. Each is a labelled placeholder that says which pane (left/right) and which part. Tab row and navigation row also show the folder of the pane's active tab, so a swap is visible.
- Modes: **side by side**, **stacked** (one above the other), **one** (only the active pane). Cycle: side by side -> stacked -> one -> side by side. Minimum pane width 380 px. The window size never changes the mode.
- Swap exchanges the two panes' content (their tab sets and view state) and keeps the active pane at the same position.
- Clicking anywhere in a pane makes it the active pane (accepted in 003; needed so the right pane can be shown in "one" mode). The active pane has a visible accent border.
- Themes: Light, Dark, System ("as in the system"), default System. Settings button opens a small flat popup (not a dialog) with the three options; the change applies at once to the whole window. Use Qt's own mechanism (`QStyleHints::setColorScheme` in Qt 6.8+ with the Fusion or default style as needed); no custom colours beyond the palette.
- All visible text through `tr()`; Ukrainian translation complete.

## Scope
1. `src/core`: `PaneLayoutMode`, `ThemeChoice`, `PaneSide`, `WindowLayoutState` (workspace from 006, chosen mode, active pane, theme; operations `cycleMode()`, `swapPanes()`, `setActivePane()`, `setTheme()`; one change notification after each real change, none for no-op calls) and the size constants (reuse `window_metrics`). Qt Core only (a `QObject` signal is fine).
2. `src/app`: main window and a pane widget bound to that state; buttons call Core operations; widgets hold no copy of the state. A start workspace in memory (left pane: home folder, right pane: temp folder; not saved).
3. Tests (Core only): defaults (side by side, left active, System theme); cycle order; mode never changes on its own; swap exchanges content and keeps the active position; swap twice restores; set active/theme notify once and not on no-op.
4. Keep everything from task 005: live resize without lag, startup speed, first maximize without black. Re-run the probes at the end.

## Out of scope
Custom title bar, real tabs, navigation, file list, tree, status messages, Transfers panel, action bar and menu contents, hotkeys, saving layout between runs, splitter between panes.

## Acceptance criteria
1. Core links Qt Core only; mode, active pane and theme exist only in Core (review).
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux with test totals in the log; 0 warnings.
3. Window minimum 780x560; at 780x560 side by side and stacked show both panes, one shows one (screenshots).
4. All visible strings via `tr()`; `duo_uk.ts` has no unfinished entries (lrelease output in the report); list the source strings in the report.
5. Every placeholder part listed in Context is present in both panes (screenshot).
6. Probes (Windows): resize 10 px step both edges 0 mismatched; startup warm median under 300 ms; first maximize at `--delay 0` 0 bad captures (5 starts). Numbers in the report.
7. Screenshots in the PR: side by side, stacked, one, swapped, Light, Dark.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Press the mode button several times: side by side -> one above the other -> one pane -> back, at any window height.
2. Click the right pane, then choose "one pane": the right pane is shown.
3. Press Swap: the folders of the left and right panes exchange; the active pane stays where it was.
4. Settings: switch Light, Dark, System. The whole window changes at once.
5. Drag the window edges quickly and maximize right after start: still no lag and no black screen.
Reply to the manager with: works / what is wrong, per number.

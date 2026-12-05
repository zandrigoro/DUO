# 003: Window shell: two panes, three modes, swap, themes

Status: todo
Roadmap item: C2
Depends on: 002 (merged)

## Goal
The main window layout from SPEC section 5 with **placeholder content**: top bar, action bar, two panes, status bar. Pane modes (side by side, stacked, one), swap, Light/Dark/System themes. The state (mode, active pane, theme) lives in Core; the window only shows it.

## Context
- `docs/SPEC.md` section 5 (window and pane layout), section 4 principle 1 (state in Core, not in the window), `docs/DECISIONS.md` (minimum window 780x560).
- Window, top to bottom: (1) top bar: "Menu" button, "Search commands" button, workspace button, cycling button for pane mode, a separate "Swap" button, settings button; (2) one action bar for the whole window (acts on the active pane), top position only for now; (3) two panes; (4) window status bar (~22 px): message on the left, "Transfers" on the right.
- Pane, top to bottom: (1) "Places | Mine" header; (2) tab row; (3) navigation row; (4) body (tree toggle and list, placeholders); (5) pane status bar. In this task each of these is a labelled placeholder rectangle; no real behaviour.
- Modes: **side by side**, **stacked** (one above the other), **one** (only the active pane). Minimum pane width 380 px. Automatic rule: if the window is shorter than ~760 px, show **one** pane automatically. (The automatic switch to stacked by narrow width never triggers because the minimum window width is 780 px; do not implement it.) The automatic switch must not overwrite the mode the user chose: when the window grows back, the chosen mode returns.
- Mode cycles in order: side by side -> stacked -> one -> side by side. "Swap" exchanges the two panes' content (their tab sets and view state) and keeps the active pane the same position.
- Themes: Light, Dark, System ("as in the system"). Default System.
- All visible text from resource files (`Resources/Strings.resx`). English source; add `Strings.uk.resx` with a Ukrainian translation of every string. Never literals in XAML or code.

## Scope
1. `src/Core`: `PaneLayoutMode` (SideBySide, Stacked, One), `ThemeChoice` (Light, Dark, System), `WindowLayoutState` (chosen mode, active pane, theme), a pure `LayoutPolicy` that returns the **effective** mode from chosen mode plus window size (rule above), and `CycleMode()` and `SwapPanes()` operations on the Workspace/layout state. Put them next to the model from task 002 and reuse its types; do not duplicate state in the App.
2. `src/App`: main window with the layout above, view models bound to Core state, buttons that call those operations. The window reports its size to the view model so `LayoutPolicy` can decide. Pane placeholders show which pane (left/right) and which part (tabs, navigation, ...) they are.
3. Theme switching: from the settings button open a small flat popup (not a dialog) with the three theme options; the change applies immediately. Use Avalonia's theme variants.
4. Visual style: simple, flat, readable; no custom colors beyond the theme defaults. The "Volumetric" shadow style is NOT in this task.
5. Tests in `tests/Tests` for Core only: `LayoutPolicy` (below and above the height threshold, mode returns after growing), mode cycling order, swap exchanging the two panes' state and keeping the active position, theme default System.

## Out of scope
Custom title bar and embedding the top bar into the window caption (use a normal separate row), real tabs, navigation, file list, tree, status messages, the Transfers panel, action bar contents, menu contents, hotkeys, saving layout between runs, other action bar positions.

## Acceptance criteria
1. Core has no Avalonia reference. Mode, active pane and theme are in Core; the App has no copy of that state (review).
2. `LayoutPolicy` and the cycle/swap operations are covered by tests; CI green on Windows, macOS, Linux.
3. The window cannot be made smaller than 780x560.
4. All visible strings come from resource files in English and Ukrainian (check that no literal text remains in XAML or code-behind; list the string keys in the report).
5. Every placeholder part listed in Context is present in both panes, and the three modes show the panes as described.
6. A short screenshot set is attached to the pull request description: side by side, stacked, one, Light, Dark (taken on Windows).

## How to verify
```
dotnet build DUO.slnx
dotnet test DUO.slnx
dotnet run --project src/App
```

## Manual checks for the author
1. Run the app. Press the mode button repeatedly: side by side -> stacked -> one -> back. Confirm it looks as expected.
2. Press Swap: the labels of the left and right panes exchange.
3. Make the window lower than about 760 px: only one pane remains. Make it taller: your chosen mode comes back.
4. Settings: switch Light, Dark, System. Confirm the whole window changes at once.
5. Try to shrink the window below 780x560: it must stop.
Reply to the manager with: works / what is wrong, per number.

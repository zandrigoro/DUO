# 009: Icon view and the view mode button

Status: done (with fix 009-fix-1, PR #18)
Roadmap item: C3 (Qt), second part (icon view). Column chooser and the tree come in later tasks.
Depends on: 008 (PR #15)

## Goal
Each pane can show its list as **icons** (tiles) as well as a table, switched **in one click** by the view mode button ▦ in the pane status bar. Same rows, same sort, same "Show hidden" as the table. The mode lives in Core (the tab's `ViewState.mode`); the window only shows it. Speed stays the main criterion: 100,000 objects must stay smooth in icon view too.

## Context
- SPEC section 5 (pane status bar: "selection, free X of Y, ▦ ▤ ↻"), `docs/DECISIONS.md` (button text/icon shows **what pressing it will give**, not the current state: rule of 2026-12-06 for the layout button; apply it here too).
- From the author's feature inventory (quoted):
  - "Table and icons (tiles): two modes of the list. Switching modes in one click."
  - Pane status bar: left the selection or "120 objects"; right "free X of Y", the "view of this folder is saved" mark next to ▦, buttons **▦ (view mode)**, ▤ (tab position) and ↻. The buttons ▦ ▤ ↻ never disappear when the pane is narrow.
  - Image thumbnails: asynchronous, with a cache: **later task**, not here.
- Task 008 built `FileListModel` (Core), `PaneList`, `ListSettings`, `FileListView` (flat `QTreeView`), the self-drawn sort arrow and `tools/list-probe`. Reuse them: icon view is a second view on the **same** model, not a second model.

## Scope
1. **Core**: switching the active tab's `ViewState.mode` (Table <-> Icons) through `WindowLayoutState` (one notification per real change, none on a no-op). Swap of panes keeps each tab's mode; each tab has its own mode (two tabs of one pane can differ; there is no tab UI yet, so test it in Core).
2. **App**:
   - Icon view: a `QListView` in icon mode (or another way if you measure it faster; say which and why) on the same model. Tiles in a grid, left to right, then down; generic folder/file icon from the style at a larger size (48 px logical at 100 % scaling, scaled with DPI); the name under it, up to 2 lines, elided in the middle if longer; uniform tile size; no per-item widgets. Hidden objects drawn the same way as in the table.
   - Keyboard in icon view: arrows move the focus in the grid, Page Up/Down, Home/End. Single selection (as in 008).
   - Switching keeps the focused object and keeps it in view.
   - The pane status bar gets a **▦ button** at the right edge. Its icon and tooltip show the mode it switches **to** ("Show as icons" / "Show as table"). Use simple self-drawn or style icons; no emoji (GDI font engine draws none).
   - The icon view has no header, so the sort cannot be changed there in this task; it shows the sort chosen in the table. (A sort menu comes later; say in the report if this feels wrong in use.)
3. **Small fix from the author's manual check of 008**: sizes under 1 KB use the short unit like the other sizes: "812 B" / "812 Б" (no plural word "bytes"/"байти"). The exact count in the tooltip stays as it is. Update the test.
4. **Tests** (Core): mode switch notifies once, no notification on a no-op; mode is per tab; swap keeps modes; default mode is Table.
5. **Probe**: extend `tools/list-probe` with an icon-view run (`--icons` or a second phase): with 101,000 objects measure first tiles visible, longest UI stall while reading and on each sort applied before the switch, switch table -> icons -> table (time to painted, longest stall), and the scroll test (Page Down and scrollbar drag 5 s). Keep the table numbers too.
6. Keep everything from 005/007/008: live resize, startup, first maximize; re-run those probes with the 100,000-object folder in the left pane **in icon view**.

## Out of scope
Thumbnails; system file icons; tile size setting or zoom (Ctrl+wheel); sort menu; column chooser; ▤ and ↻ buttons; "free X of Y"; per-folder view memory; tree; multi-selection; opening folders (C4).

## Acceptance criteria
1. Mode lives only in Core; icon view uses the same model as the table (review).
2. Tests from Scope 4 pass; CI green on Windows, macOS, Linux with test totals in the log; 0 warnings.
3. list-probe on Windows, 101,000 objects, icon view: first tiles visible under **500 ms**; no UI-thread stall over **50 ms** while reading, sorting or switching the mode; switch to painted under **100 ms**; scroll test with **no frame over 33 ms** and at most 1 % over 16 ms. Table numbers still within the 008 limits. Numbers in the report.
4. Probes from 005/007 with the 100,000-object folder in icon view: resize 10 px step 0 mismatched; first maximize at `--delay 0` 0 bad captures. Warm start with default folders median still under 300 ms.
5. All visible strings via `tr()`; `duo_uk.ts` has no unfinished entries.
6. Screenshots in the PR: both panes in icon view (Light and Dark), one pane in table and one in icons, a long name elided in a tile, the ▦ button with its tooltip.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
0. A small file (under 1 KB) shows its size as "812 Б", not "812 байтів".
1. Press ▦ in the bottom right of a pane: the list becomes icons; press again: back to the table. The other pane does not change.
2. In icon view move with the arrow keys; switch back to the table: the same object is still selected.
3. Sort the table by Size, then switch to icons: the icons are in the same order.
4. Settings, "Show hidden": hidden objects appear and disappear in icon view too.
5. Run the list probe (the command is in the report) and scroll the 100,000-object folder in icon view with the wheel and the scrollbar: smooth, no jerks. Drag the window edges: still smooth.
Reply to the manager with: works / what is wrong, per number.

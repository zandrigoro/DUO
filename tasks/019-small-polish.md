# 019: Small polish: tighter place rows, full path tooltip, check marks in Settings

Status: done (PR #52, accepted 2026-12-08)
Roadmap item: polish of C3-C5 (author's manual check of 018, 2026-12-08), before C6.
Depends on: 018 (PR #46)

## Goal
Three small things the author noticed. Nothing else changes.

## Scope
1. **Tighter two-line rows** in the history journal, the "All tabs" list and the list under the address while typing (`NamePathDelegate`, 018-fix-2).
   - Author: the space between entries looks a little too large ("just a little").
   - Reduce the padding **between entries** by about a third: for example from the current top/bottom padding to 3 px each at 100 % scale. Keep the name and the path visually together: at most 1 px between the two lines.
   - Keep the selection, hover, the active-tab mark and the grey dot centred on the row. Keep the popups' height rule (about 12 entries), so more entries fit in the same height or the popup gets a little shorter.
   - Give the row height before and after, in pixels at 100 % and 150 %, in the report.
2. **Full path tooltip on the address field.**
   - When the address shows segments and some of them are hidden behind «, hovering anywhere over the address field shows the **full path** of the current folder as a tooltip (native separators). This is the same as the tab tooltips.
   - When all segments are visible, no tooltip: it would only repeat what is shown.
   - The « button keeps its own tooltip if it has one; the segment buttons keep theirs.
   - Edit mode (Ctrl+L): no tooltip.
3. **Check marks in the Settings menu.**
   - The checkable items ("Показувати приховані", "Зберігати історію", the theme items) show **no tick** when checked (report 018). The cause is the windows11 style drawing the tick from "Segoe Fluent Icons", which the 005-fix-2 placeholder font hides.
   - Draw the tick yourself, as task 011 did for the column menu (reuse that code if possible, so all menus with ticks look the same). Radio-style items (the theme) get the same tick or a painted dot, whichever 011 uses for exclusive items.
   - Check light and dark themes.
4. Nothing else changes.

## Acceptance criteria
1. Screenshots (Ukrainian UI, light and dark): the history popup and "All tabs" with the tighter rows; the address with « and its tooltip; the Settings menu with ticks shown.
2. Row heights before and after in the report; `DUO_HISTORY_PROBE` still under 50 ms to open and 16 ms per key.
3. A test or probe check that the address tooltip is set when segments are hidden and empty when all are visible.
4. Startup-probe median the same as `main` within ±10 ms (no font scan from the tick).
5. CI green on Windows, Linux and macOS, no "not ok" line, 0 warnings.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
startup-probe --warm-only --runs 9   (alternate with main)
```

## Manual checks for the author
1. Open the history (clock) and "All tabs" (⌃⌄): the entries sit a little closer.
2. Go into a deep folder so the address shows «. Hover over the address: the full path shows.
3. Open "Налаштування": the checked items have a tick.

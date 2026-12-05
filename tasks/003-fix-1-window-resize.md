# 003-fix-1: Fixes after the author's manual check of task 003 (three problems)

Status: todo (updated after the author's second report)
Roadmap item: C2 (fix for task 003, pull request #3)
Work on the **existing** branch `task/003-window-shell` and push to the same pull request. Do not open a new one. Add a section "Fix 1" to `reports/003.md`.

## Problems found by the author (Windows 11)
Problem 1 is the resize drawing issue below. Problems 2 and 3 are described right after it, in "Problem 2" and "Problem 3". Fix all three.

## Problem 1 (found in the manual check)
Resizing the window by its top or bottom edge is fine. Resizing by the **left or right edge** (the author's screenshots mostly show the right edge) goes wrong while dragging:
1. Sometimes the title bar (caption with minimize/maximize/close) is **wider** than the content below it: the content stops short and a strip to the right of it is empty or shows what is behind the window. A faint ghost outline of the previous window edge is visible.
2. Sometimes the content is **wider** than the window: the right part is cut off ("Settings" button and "Transfers" text are clipped at the window edge) while the title bar is already at the new width.
So the title bar (system frame) and the content (Avalonia client area) are at different widths during the drag. **After the author releases the mouse button everything aligns correctly.** So the problem exists only while dragging (the content is redrawn late). It is cosmetic but visible; fix it if a reasonable way exists.

## Goal for problem 1
During and after a sideways resize the title bar, the content and the window edge always have the same width. No clipping, no empty strip, no ghost.

## Scope
1. Reproduce on Windows: drag the right edge and the left edge slowly and fast, drag the corners, maximize and restore, snap to a screen half (Win+Left/Right), change screen scaling if possible.
2. Find the cause by experiment, not by guessing. Candidates to test, one at a time: Avalonia Windows rendering mode (`Win32PlatformOptions`: render mode, composition mode, compositor on/off), layout of the root element (a fixed or unconstrained width somewhere, `HorizontalAlignment`, a `Grid`/`DockPanel` that is wider than its parent, a `ScrollViewer` or a `MinWidth` on a child), the way the window reports its size to the view model (`LayoutPolicy` input), anything that sets `Width` explicitly.
3. Apply the smallest fix that makes the behaviour correct. Describe in the report: the cause, what you tried (including what did **not** help), and why the fix works.
4. If the cause is a known limitation of Avalonia on Windows (late redraw during live resize) that cannot be removed, say so with evidence and propose the least bad workaround (for example a different rendering mode if it is not slower, or a background that hides the gap). Do not spend more than a reasonable effort: an honest 'cannot be fixed, here is the evidence' is an acceptable result.
5. Check that the other behaviours from task 003 still work (modes, swap, themes, minimum size 780x560).

## Problem 2: only the left pane is visible in a non-maximized window
Observed: maximized, the mode button works (side by side, stacked, one all show correctly). In a normal (not maximized) window only the left pane is ever visible, whatever mode is chosen. Screenshot: the button says "Stacked (one pane: window too low)" but only the left pane is shown.
Cause (a flaw in the task text written by the manager, plus the default size): the default window height set by the worker is 700 px, and the automatic rule "window lower than ~760 px shows one pane" applies to every mode. So the default window is always "too low".
Decision (**author**, recorded in `docs/DECISIONS.md` 2026-12-06 "No automatic pane mode switch by window size"; it replaces an earlier manager proposal "only for stacked"): **remove the automatic switch completely.** The shown pane mode is always the mode the user chose, at any window size. Also set the default window size to 1100x800. `docs/SPEC.md` section 5 point 3 is already updated.
Scope for problem 2:
- `src/Core/Layout`: remove `OnePaneBelowHeight`, `EffectiveMode`, `IsOnePaneForced`, `WindowHeight` and `SetWindowHeight` if nothing else needs them; the shown mode is `ChosenMode`. Keep `MinWindowWidth`, `MinWindowHeight`, `MinPaneWidth`, `Next`.
- `src/App`: the mode button shows only the chosen mode. Remove the `ModeForcedOneFormat` string from both `.resx` files (key lists stay identical). Window size reporting stays only if problem 1 or 3 needs it.
- Tests: remove the threshold tests; add a test that the shown mode equals the chosen mode for every mode. Keep cycle, swap and theme tests. Replace the screenshot `low-window-forced-one.png` with a low window (e.g. 1100x600) in side-by-side mode showing two panes.
Acceptance: grep for 760 and `OnePaneBelowHeight` in `src` finds nothing; a window of 780x560 in side by side shows both panes, in stacked shows both panes, in one shows one; CI green.

## Problem 3: the mouse cursor is far from the window border when resizing
Observed: when the author wants to resize by the left or right edge, the resize cursor appears **far outside** the visible window frame; on the left side the distance is very large. Top and bottom edges are fine. No screenshot (the cursor disappears when taking one). The screen is a 2560x1080 ultra-wide monitor, Windows 11, system scaling unknown: **record the scaling value in the report**.
Likely related to Problem 1 (frame and content disagree on the size of the window). Investigate together: window decorations and the invisible resize border (extended client area settings, `SystemDecorations`, `ExtendClientAreaToDecorationsHint`, `ExtendClientAreaChromeHints`, `ExtendClientAreaTitleBarHeightHint`), DPI handling, and anything that adds transparent margins around the window. Find the cause by experiment, as in problem 1.
Acceptance: the resize cursor appears within a few pixels of the visible window edge on all four sides; the report names the cause. If it cannot be fixed, show evidence and the best workaround.

## Out of scope
Custom title bar, new features, other layout changes.

## Acceptance criteria
1. Dragging the left edge, right edge and corners: content, title bar and window edge match during the drag, with no clipping and no empty strip, **or** the report proves that this is a platform limitation and shows the best workaround. After release it must always be correct (it already is). Attach 3 screenshots to the PR: mid-drag right edge, mid-drag left edge, after release.
2. The report states the root cause (or the evidence that there is none to remove) and what was tried.
3. Tests and CI stay green on Windows, macOS, Linux.
4. Nothing from the Core/App separation rules is broken.

## How to verify
```
dotnet build DUO.slnx
dotnet test DUO.slnx
dotnet run --project src/App
```

## Manual checks for the author
0. Problems 2 and 3: in a normal window press the mode button through side by side, stacked, one (both panes must show in the first two at any window height). Move the mouse toward the left and right edges: the resize cursor must appear right at the edge.
1. Drag the right edge of the window slowly, then fast, left and right. Then the left edge. Then a corner.
2. Look at the title bar, the content and the window edge at the same time.
3. Report: ok / still wrong (which of the two cases above).

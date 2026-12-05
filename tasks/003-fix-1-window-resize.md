# 003-fix-1: Window content out of sync with the window frame when resizing sideways

Status: todo
Roadmap item: C2 (fix for task 003, pull request #3)
Work on the **existing** branch `task/003-window-shell` and push to the same pull request. Do not open a new one. Add a section "Fix 1" to `reports/003.md`.

## Found by the author in the manual check (Windows 11)
Resizing the window by its top or bottom edge is fine. Resizing by the **left or right edge** (the author's screenshots mostly show the right edge) goes wrong while dragging:
1. Sometimes the title bar (caption with minimize/maximize/close) is **wider** than the content below it: the content stops short and a strip to the right of it is empty or shows what is behind the window. A faint ghost outline of the previous window edge is visible.
2. Sometimes the content is **wider** than the window: the right part is cut off ("Settings" button and "Transfers" text are clipped at the window edge) while the title bar is already at the new width.
So the title bar (system frame) and the content (Avalonia client area) are at different widths during the drag. **After the author releases the mouse button everything aligns correctly.** So the problem exists only while dragging (the content is redrawn late). It is cosmetic but visible; fix it if a reasonable way exists.

## Goal
During and after a sideways resize the title bar, the content and the window edge always have the same width. No clipping, no empty strip, no ghost.

## Scope
1. Reproduce on Windows: drag the right edge and the left edge slowly and fast, drag the corners, maximize and restore, snap to a screen half (Win+Left/Right), change screen scaling if possible.
2. Find the cause by experiment, not by guessing. Candidates to test, one at a time: Avalonia Windows rendering mode (`Win32PlatformOptions`: render mode, composition mode, compositor on/off), layout of the root element (a fixed or unconstrained width somewhere, `HorizontalAlignment`, a `Grid`/`DockPanel` that is wider than its parent, a `ScrollViewer` or a `MinWidth` on a child), the way the window reports its size to the view model (`LayoutPolicy` input), anything that sets `Width` explicitly.
3. Apply the smallest fix that makes the behaviour correct. Describe in the report: the cause, what you tried (including what did **not** help), and why the fix works.
4. If the cause is a known limitation of Avalonia on Windows (late redraw during live resize) that cannot be removed, say so with evidence and propose the least bad workaround (for example a different rendering mode if it is not slower, or a background that hides the gap). Do not spend more than a reasonable effort: an honest 'cannot be fixed, here is the evidence' is an acceptable result.
5. Check that the other behaviours from task 003 still work (modes, swap, themes, minimum size 780x560, automatic one-pane below ~760 px height).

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
1. Drag the right edge of the window slowly, then fast, left and right. Then the left edge. Then a corner.
2. Look at the title bar, the content and the window edge at the same time.
3. Report: ok / still wrong (which of the two cases above).

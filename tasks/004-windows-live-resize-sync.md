# 004: Windows: keep content in step with the frame during live resize

Status: cancelled (2026-12-06: the author replaced Avalonia with Qt 6 Widgets; see task 005)
Roadmap item: C2 follow-up / "Open checks on Avalonia"
Depends on: 003 (merged, PR #3)

## Goal
While the user drags a window edge on Windows, the content must stay in step with the window frame and title bar: no lag behind the frame, no see-through strip, no clipped content. The author considers the current lag unacceptable (2026-12-06).

## Context
- `reports/003.md`, section "Fix 1": measurements with every `Win32PlatformOptions` rendering/composition mode. None removes the lag; at fast drag 30-50 % of captures are off by up to 50-90 px. Cause: DWM draws the frame at the new size at once, Avalonia's composition swap chain presents a frame or more later.
- Known upstream: AvaloniaUI/Avalonia issue #9103 (flicker/lag on resize with DirectComposition). Background: https://raphlinus.github.io/personal/2018/04/08/smooth-resize.html
- A technique that reportedly removes most of it in another app (Rune, issue anomalyco/rune#2113): **during the drag only** (between `WM_ENTERSIZEMOVE` and `WM_EXITSIZEMOVE`) present each frame synchronously into the window's redirection surface (copy-model / GDI-compatible present) inside `WM_PAINT` for that size step, keep old client pixels with `WVR_VALIDRECTS` in `WM_NCCALCSIZE`, suppress background erase; outside the drag use the normal composition path. Reported result: about 1-5 % late frames instead of most.
- Architecture rules: everything Windows-specific stays behind the Platform layer or in a Windows-only App part; Core unchanged. Only documented Windows APIs. No fork of Avalonia unless the report shows there is no other way (then stop and ask, see below).

## Scope
1. Reuse the measuring tool from Fix 1 (commit it this time under `tools/ResizeProbe/`, Windows-only, not part of the app build) so results are comparable. Measure the current state first (baseline), by hand speed too, not only by program.
2. Try, one at a time, and measure each:
   a. Hook the window procedure (`Win32Properties.AddWndProcHookCallback` or the equivalent in Avalonia 12) to handle `WM_ENTERSIZEMOVE` / `WM_EXITSIZEMOVE`, and during the drag force a synchronous layout + render + present for each `WM_SIZE`/`WM_PAINT` before returning (e.g. Avalonia's own synchronous render pass, then `DwmFlush`).
   b. During the drag switch to a redirection-surface present (Avalonia `CompositionMode.RedirectionSurface` or software/GDI present) if Avalonia allows switching at run time; otherwise the closest documented way.
   c. `WM_NCCALCSIZE` returning `WVR_VALIDRECTS` and no background erase during the drag (removes the ghost and the see-through strip).
   d. As a fallback only: fill any strip with the theme background colour (window class brush / DWM caption colour) so no see-through strip or ghost is visible.
3. Keep the best combination that is not slower in normal use (check idle CPU and a normal resize). Put Windows-only code in one clearly named place; Linux and macOS behaviour unchanged.
4. Report: table "technique -> mismatched captures, worst px" for slow, hand and fast drags, left and right edges; what was kept and why; what did not help.

## Out of scope
Custom title bar, other OS, any feature work.

## Stop and ask
If the only working fix needs a patched/forked Avalonia, or undocumented Windows APIs, stop after measuring and write it under "Blocked" with the evidence and the estimated cost. Do not fork without the author's decision.

## Acceptance criteria
1. At a normal hand drag speed: content, title bar and window edge stay together (no visible strip or clipping) on the right edge, left edge and corners. Report numbers prove it (target: under 5 % mismatched captures, none over 4 px).
2. At very fast drag: no see-through strip and no ghost; any remaining lag numbers are in the report.
3. No change in behaviour on Linux and macOS; Core untouched; CI green on three OS.
4. Screenshots in the PR: mid-drag right edge, mid-drag left edge, fast drag.

## How to verify
```
dotnet build DUO.slnx
dotnet test DUO.slnx
dotnet run --project src/App
```

## Manual checks for the author
1. Drag the right edge, then the left edge, slowly and fast. Then a corner.
2. Watch the title bar, the buttons on the right ("Settings") and the window edge together.
3. Reply: ok / still lags (which edge, slow or fast).

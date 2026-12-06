# resize-probe (Windows only)

Measures whether the window content follows the window frame while a window edge is dragged
("live resize"). It is a test tool, not part of DUO. It works with any program that has a
row of buttons at the top of its window (it was also used on the old Avalonia build).

**It takes over the mouse for about two minutes. Do not touch the mouse while it runs.**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\resize-probe\Release\resize-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--out DIR` (default `resize-probe-out`), `--runs N` (default 3),
`--steps 2,10,25` (px per mouse move), `--distance PX` (default 300), `--interval MS`
(time between mouse moves, default 8).

Output: one line per run on the console, `results.csv`, and for every run two captures:
`*-middle.bmp` (when the edge is farthest out) and `*-worst.bmp` (the most mismatched capture).

## What it does

1. Starts the program, puts a full-screen magenta window behind it and makes the program
   window topmost at 500,60.
2. For each edge (right, then left), each step size and each run: presses the left mouse
   button just outside the visible frame (in the Windows resize border), moves the cursor
   `distance` px outwards in steps of 2 px (slow, ~210 px/s), 10 px (hand speed, ~1050 px/s)
   or 25 px (fast, ~2600 px/s), one move every 8 ms, then back to the start, and releases.
3. A second thread captures the screen every ~30 ms during the drag and measures, in each capture:
   - the frame edges: where the magenta stops in a row inside the title bar (the title bar,
     close button and frame are drawn by Windows, so this is "the frame");
   - the left gap: first top-row button against the left frame edge, and the right gap:
     right frame edge against the right-most top-row button (found by matching a 120x9 px
     strip of the top row taken before the drag);
   - see-through: magenta pixels inside the frame (content not drawn yet).
4. After release it measures the gaps again. A capture is **mismatched** when either gap
   differs by more than 3 px from its value after release, or when the top row cannot be
   found at all ("garbled": smeared or ghost content).

The speeds are produced by a program, not a hand; they are named slow / hand / fast by
analogy only.

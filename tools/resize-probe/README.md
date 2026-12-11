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
(time between mouse moves, default 8), `--app-args "ARGS"` (added to the program's command
line, for example `--app-args "--left C:\Big"`; also in maximize mode).

The screen (task 033): `--screen builtin` (the default) works on the computer's own screen, the
laptop panel (Windows reports it as an internal or embedded display output); without one it takes
the primary screen. `--screen primary` takes the primary screen, `--screen N` the N-th screen of
the list the probe prints at the start (`screen 1: \\.\DISPLAY2 2560x1440 at 0,0, primary` …
`<- used`). The magenta backdrop, the window (500,60 from the screen's corner, or in the middle when it is
too wide for that; a warning says when the edge has less room than `--distance`), the mouse and the
captures are all on that screen. In `--start` mode the captures are of that screen, but DUO opens
its window where it wants (the primary screen, or the place in a saved state given with
`--app-args "--state FILE"`).

Output: one line per run on the console, `results.csv`, and for every run two captures:
`*-middle.bmp` (when the edge is farthest out) and `*-worst.bmp` (the most mismatched capture).

## What it does

1. Starts the program, puts a magenta window over the whole chosen screen behind it and makes
   the program window topmost at 500,60 from the screen's corner.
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
5. Frame times (DUO only): the tool starts the app with the environment variable
   `DUO_RESIZE_PROBE` set to `<out>/frames.txt`. DUO then appends one line per resize frame:
   `frame <wall us> <width> <frame ms> <resize ms> <paint ms>`, where the frame runs from the
   start of handling a resize of the window to the end of handling the paint after it (see
   `src/app/resize_probe.h`). For the frames while the mouse button is down, the console line
   and `results.csv` give the count, the frames over 16 ms and the longest frame. Other
   programs ignore the variable and show 0 frames.
6. Frame parts (DUO only): each frame line also holds `part=ms` fields. DUO times every event
   it delivers inside the frame (the event's own time, without the events it sends in turn)
   and adds it to one part: `win_resize` and `win_paint` (the native window's resize and
   paint: Qt's own work such as the new backing store, background fills and the copy to the
   screen), `layout` (resize, move and layout events of widgets), `rows_l` / `rows_r` (table
   rows of the left / right pane), `tiles_l` / `tiles_r` (icon view tiles), `header_l` /
   `header_r` (column headers), `paint_other` (every other widget), `events_other`. After all
   runs the tool prints mean / median / 90 % / longest of each part for the frames while the
   mouse button was down.

The speeds are produced by a program, not a hand; they are named slow / hand / fast by
analogy only.

## Maximize mode

```powershell
.\build\tools\resize-probe\Release\resize-probe.exe .\build\src\app\Release\duo.exe --maximize
```

Options: `--out DIR`, `--starts N` (fresh app starts per method, default 5), `--delay MS`
(wait after the window appears before the first maximize, default 1000), `--watch MS`
(captures after each maximize, default 1000).

For each method (`api`: `ShowWindow(SW_MAXIMIZE)`; `dblclick`: a double click in the middle of
the title bar) and each fresh start, it starts the program in front of the magenta backdrop,
maximizes it, restores it and maximizes it again. During each maximize it captures the whole
screen every ~16 ms (in practice ~30-40 ms; kept at 1/4 size) and, after `--watch` ms, takes
the settled picture. Measured only in the **new area** (maximized client area minus the old
frame):

- **dark**: pixels with grey < 48;
- **foreign**: pixels whose colour (5 bits per channel) does not occur in the settled picture
  of that area and is not the magenta backdrop (the backdrop is what was there before the
  window grew);
- a capture is **bad** when dark or foreign is above 10 % of the new area;
- **final look**: time of the first capture from which on fewer than 1 % of the new-area
  pixels differ (grey difference > 8) from the settled picture. It includes the Windows
  maximize animation.

Output: one line per maximize, `maximize-results.csv`, `maximize-captures.csv` (every
capture), and the worst capture of each maximize as `max-*-worst.bmp`.

## Start mode (task 017: restored maximized window)

```powershell
.\build\tools\resize-probe\Release\resize-probe.exe .\build\src\app\Release\duo.exe --start --starts 40 --app-args "--state C:\path\state-max.json"
```

Starts DUO `--starts` times (default 5) with the given arguments, for example a saved state
whose window is maximized. For each start it captures the whole screen every ~16 ms from just
before the start until `--watch` ms (default 1000) after the window appeared, then compares
each capture with the settled window: a capture is **bad** when more than 10 % of the window's
client area is dark (grey < 48) where neither the screen before the start nor the settled
window is dark (a black first frame). Prints one line per start (also whether the window was
maximized and in front) and the totals; writes `start-results.csv` and the worst capture of
a start with bad captures as `startNN-worst.bmp`. Nothing is moved or clicked.

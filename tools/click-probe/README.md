# click-probe (Windows only)

Checks the double-click that programmable mouse buttons send (task 013-fix-1): mouse software
set to "double-click" injects two left clicks with `SendInput`, often at once. It is a test
tool, not part of DUO.

**It takes over the mouse for about one minute. Do not touch the mouse while it runs.**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\click-probe\Release\click-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--work DIR` (default `%TEMP%\duo-click-probe`), `--only MODE` (one of the modes
below), `--keep-logs` (keep each run's log even when all cases passed).

## What it does

1. Makes `work\folder` with `target\inner`, `another` and `file.txt`.
2. For each mode it starts DUO with `--left work\folder --right work\folder` and the environment
   variable `DUO_CLICK_PROBE` (a log file). With it, DUO (`src/app/click_probe.cpp`) logs every
   mouse press, release and double-click it gets and runs these cases: the `target` row in the
   table (left pane active; right pane while the left is active; left pane while the right is
   active), the `target` tile in the icons (active, inactive), the `target` node of the tree
   (active, inactive; the pane shows `target\inner` there). For each case DUO writes the screen
   point to click; the tool moves the mouse there and injects:
   - `left-double-0ms`: left down, up, down, up in one `SendInput` call;
   - `left-double-5ms`, `left-double-30ms`: two left clicks, 5 or 30 ms apart;
   - `middle-then-left-double-0ms`: a middle click, then the 0 ms double-click;
   - `middle-only`: a middle click (nothing may open).
3. DUO writes whether the folder `target` was opened and how many moves there were; the tool
   prints `ok` or `WRONG` per case and exits with 1 when a case was not as expected.

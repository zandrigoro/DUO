# click-probe (Windows only)

Checks the double-click that programmable mouse buttons send (task 013-fix-1): mouse software
set to "double-click" injects two left clicks with `SendInput`, often at once. It is a test
tool, not part of DUO.

**It takes over the mouse for about two minutes. Do not touch the mouse while it runs.**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\click-probe\Release\click-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--work DIR` (default `%TEMP%\duo-click-probe`), `--only MODE` (one of the modes
below), `--keep-logs` (keep each run's log even when all cases passed).

## What it does

1. Makes `work\folder` with `target\inner`, `another`, `third`, a deep folder under `target\inner` and `file.txt`.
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
   - Popup modes (task 016-fix-1; DUO also gets `DUO_CLICK_PROBE_POPUPS`):
     - Cases:
       - the folder `target` in the drop-down of the `folder` segment (the pane shows
         `folder\another`; left pane active, and the right pane while the left is active);
       - the last hidden segment in the « menu (the pane shows
         `target\inner\long-name-to-hide-segments-1\...-4`; left and right pane);
       - the first tab in the "All tabs" list while the last tab is active.
     - The tool moves the mouse there and injects:
       - `popup-click`: a left click; opens in the current tab;
       - `popup-ctrl-click`: Ctrl held down (`SendInput` keyboard input) and a left click;
         a new tab behind;
       - `popup-ctrl-shift-click`: Ctrl+Shift and a left click; a new tab in front;
       - `popup-middle`: a middle click; a new tab behind;
       - `popup-shift-middle`: Shift and a middle click; a new tab in front.
     - In the "All tabs" list a left click (any modifiers) only switches to the tab, and the
       middle button does nothing there.
     - Task 016-fix-2: Ctrl+click and the middle button open a tab behind and keep the
       drop-down and the « menu open. In those two modes each case goes on in the same open
       popup:
       - a second folder (`third` in the drop-down, the hidden segment before the last in «)
         must give a second tab behind, with the popup still open;
       - then the popup is closed with Esc (`popup-ctrl-click`) or with a plain click outside
         it, on the tab after the active one (`popup-middle`). The popup must be closed, and
         nothing else may change (no tab switch).
     - Every other click that opens something must close the popup.
3. DUO writes whether the folder `target` was opened and how many moves there were (popup
   modes: `current`, `behind`, `front`, `switched` or `nothing`, from the pane's tabs before
   and after, and whether the popup is still open); the tool
   prints `ok` or `WRONG` per case and exits with 1 when a case was not as expected.

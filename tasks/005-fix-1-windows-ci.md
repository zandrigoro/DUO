# 005-fix-1: Windows CI cannot install Qt; black screen on the first maximize

Status: done
Roadmap item: C0 (Qt), fix for task 005 (pull request #5)
Work on the **existing** branch `task/005-qt-skeleton` and push to pull request #5. Add a section "Fix 1" to `reports/005.md`.

## Problem
CI run on commit d1a02c4: macOS and Linux green (6 tests passed). **Windows red** at step "Install Qt": aqtinstall prints `ERROR : Failed to locate XML data for Qt version '6.11.3'` (and a checksum warning for `qt6_6113/Updates.xml`). So 6.11.3 cannot be installed by the action either, not only 6.12. Build and tests never ran on Windows.

## Scope
1. Make the Windows job install Qt, preferably **6.12.1** (same as local and the other OS). Options, in this order:
   a. `jurplel/install-qt-action` with `aqtsource` set to aqtinstall from git, **pinned to the commit** that contains the Qt 6.12 Windows repository fix (name the commit in the report).
   b. A small CI step that downloads the official archives from download.qt.io (as you did locally), verifies each against the published SHA-1/SHA-256, and unpacks them; cache the result.
   c. Only if a and b fail: the newest Qt 6 version the action can really install on Windows (verify it exists in the repository first), and say so in the report.
2. For problem 1 do not change app code. Keep all three jobs building with warnings as errors and running the tests (`--no-tests=error`).

## Problem 2: black full screen on the first maximize (author's manual check, Windows 11, 2560x1080, 100 %)
Quote from the author: when switching from a normal window to maximized, **first the whole screen area of the window turns black, and only then the window content grows**. It happens **only on the first maximize after each start**; later maximize/restore cycles look normal. Reproduces on every new start. Everything else (live resize, startup) was OK for the author.

Likely direction (a guess, confirm by experiment): on the first maximize the window grows to a size it has never had, so Windows/DWM shows the new area before Qt has painted it (no class background brush, or the backing store / first full-size layout and text shaping with the GDI font engine takes a frame or more); later maximizes reuse what is already allocated and laid out.

Scope for problem 2:
1. Reproduce and measure: extend `tools/resize-probe` (or add a mode) that maximizes the window (`ShowWindow(SW_MAXIMIZE)` and also a double click on the title bar) right after start, captures the screen every ~16-30 ms, and counts captures where the window area is black (or another colour than the app's background) inside the new rectangle. Run 5 fresh starts; also measure the second maximize for comparison.
2. Try, one at a time, and measure each: give the native window a background that matches the Qt palette (e.g. handle the first paint/erase so Windows fills the new area with the window colour instead of black); pre-warm the first full-size layout (e.g. lay out/paint once at screen size before showing, without visible flicker); check whether the GDI font engine change plays a role (compare with `QT_QPA_PLATFORM=windows`); any documented Qt attribute that affects this. Keep the smallest fix that removes the black frame without slowing startup (re-run the startup probe; warm median must stay under 300 ms).
3. Report the cause, what helped and what did not, with the numbers.

## Acceptance criteria
1. CI green on Windows, macOS and Linux on the head commit of PR #5; the Windows log shows the test totals (`# pass 6`) and the installed Qt version.
2. The report names the Qt version used on each OS and how it is installed.
3. First maximize after a fresh start: no black (or other foreign colour) capture in 5 of 5 starts; the second maximize stays as good as before. Startup warm median still under 300 ms.
4. Live resize numbers from task 005 are not worse (re-run the 10 px step on both edges once).

## How to verify
Push and read the CI result of the pull request (all three jobs, their "Test" step).

## Manual checks for the author
1. Start the app and maximize it right away (button and double click on the title bar): no black screen first. Close and repeat 3 times.
2. Drag the edges again quickly: still no lag.
Reply to the manager with: ok / what is wrong, per number.

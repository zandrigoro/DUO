# 005-fix-2: No black screen when maximizing right after start

Status: todo
Roadmap item: C0 (Qt), fix for task 005 (pull request #5)
Work on the **existing** branch `task/005-qt-skeleton` and push to pull request #5. Add a section "Fix 2" to `reports/005.md`.

## Problem
Author's manual check after Fix 1: if he waits ~1 s after start, the first maximize is clean. If he maximizes **earlier**, the screen still goes black first. This matches the limit in the Fix 1 report (maximize within ~0.7 s waits for the background font scan: 15-19 black captures at 200 ms delay). The author wants it fully fixed: **no black at any delay, startup not slower.**

## Cause (from Fix 1, confirmed in Qt 6.12 and current Qt `dev` source)
`QWindowsWindow::handleWindowStateChange()` calls `updateCustomTitlebar()` on every non-minimized state change, also for windows with the system title bar. It draws with `defaultFont()` at `QFont::Thin` and "Segoe Fluent Icons"/"Segoe MDL2 Assets" at `QFont::Thin`. No Thin style exists, so `QFontDatabasePrivate::findFont` gets `score > 0` and calls `QWindowsFontDatabase::populateFamilyAliases`, which calls `populateFamily` for **every** family once per process (~0.7 s with ~1500 fonts), on the UI thread, inside `WM_SIZE`. Upstream `dev` still does this.

## Scope
Try in this order; measure each with `resize-probe --maximize` at `--delay` 0, 100, 200, 500 ms (5 fresh starts each) plus the startup probe. Keep the first one that meets the criteria; keep the `FontWarmup` thread only if it is still needed.
1. **Make the title-bar font requests exact, so the full scan is never triggered by a maximize.** Find out by experiment what makes `match()` return `score == 0` for these two requests (e.g. an application font registered with `QFontDatabase::addApplicationFont` from our own tiny font file whose family and weight match the request exactly, Thin, with the glyphs Qt draws there, or another documented `QFontDatabase`/`QFont` API such as substitutions, if it gives an exact match). Requirements: our own font file made by us (no renamed third-party font, licence clean), embedded as a Qt resource, Windows only, no effect on any other text in the app (prove by screenshot comparison of the whole window before/after), and no change to the visible system title bar. Write in the code why it exists and when it can be removed (when Qt stops calling `updateCustomTitlebar()` for system title bars).
2. If 1 is not possible: **hold a maximize until the warm-up is done.** While the `FontWarmup` thread runs, a maximize request (maximize button, title-bar double click, Win+Up, snap to the top edge) is deferred and applied as soon as the thread ends; the window keeps its normal look meanwhile. Win32 message handling goes through a Platform-layer interface in `Core/Platform` with the Windows implementation (no Win32 calls in the app code), or Qt API (`QAbstractNativeEventFilter`) if that is enough. Report how long the maximize is delayed at each `--delay`.
3. Do not switch back to the DirectWrite font engine (startup 668 ms) and do not build a patched Qt.

## Acceptance criteria
1. First maximize after a fresh start: **0 black or foreign captures** at `--delay` 0, 100, 200, 500 ms, 5 of 5 starts each, by API and by title-bar double click.
2. Startup warm median under 300 ms (realistic method from Fix 1), live resize 10 px step still 0 mismatched.
3. For option 1: whole-window screenshots before/after are identical apart from the window title; for option 2: the delay of the maximize is reported.
4. CI green on Windows, macOS, Linux.
5. The report includes a short, ready-to-file Qt bug report text (title, steps, expected/actual, the source lines) about `updateCustomTitlebar()` running for windows with a system title bar. Do not file it; the author decides.

## Manual checks for the author
1. Start the app and maximize it **immediately** (button, then double click on the title bar), 3 times each: no black screen.
2. Start the app a few times: still opens instantly.
Reply to the manager with: ok / what is wrong, per number.

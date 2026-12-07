# 013-fix-1: a double-click sent by a programmed mouse button does not open a folder

Status: done (PR #30, accepted 2026-12-07)
Fixes: task 013 (PR #30). Push to the same branch `task/013-basic-navigation`; no new pull request.

## Problem
The author checked 013 by hand: everything works as planned, except one thing. His mouse has programmable buttons; the **middle button is set to "double-click"** in the mouse's own software. In Windows Explorer and other programs this opens a folder; **in DUO nothing happens**. A normal double-click with the left button works.

Mouse software usually sends such a "double-click" as two left clicks (down, up, down, up) injected with `SendInput`, often with **0 ms between them** and sometimes with no mouse move events between; some programs send the middle button event too, or instead.

## Scope
1. Reproduce on Windows without the author's mouse: a small test tool or probe option that injects two left clicks with `SendInput` with 0 ms and with a few ms between them, over a folder row of the list (table and icon view) and over a tree node, in the active and in the **inactive** pane (the first click also makes the pane active: check that this does not eat the second click, for example by a refresh of the view between the clicks). If the cause is something else, find it: log the mouse events DUO receives (type, button, time, position) during the injected double-click.
2. Fix it so that such a double-click opens the folder in the list exactly like a normal double-click, in both panes and both views. In the tree a single click already opens the folder; the double-click there must not do anything worse (no second navigation, no stuck state).
3. The middle button itself: if the injected sequence also carries middle-button events, DUO must not react to them now (later, with tabs in C5, a middle click on a folder will open a new tab; the same left double-click must still open the folder in the current tab).
4. Nothing else changes.

## Acceptance criteria
1. The cause found is in the report (with the logged event sequence).
2. The injected double-click (0 ms and a few ms) opens a folder in the active and in the inactive pane, table and icon view; result in the report.
3. CI green on Windows, macOS, Linux with test totals and no "not ok" line; 0 warnings.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Press the programmed middle button (double-click) on a folder in the list, in the left and in the right pane, in the table and in the icons: the folder opens.

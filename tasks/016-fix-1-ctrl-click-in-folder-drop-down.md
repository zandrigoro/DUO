# 016-fix-1: Ctrl+click in the address drop-down opens in the current tab

Status: done (PR #38, accepted 2026-12-07; PR #36 was already merged, so the fix came as a new PR)
Fixes: task 016 (PR #36). Push to the same branch `task/016-tabs`; no new pull request.

## Problem
The author checked 016 by hand. Everything works (also a real mouse click on "Duplicate to other pane"), except one thing:
**In the folder drop-down of an address segment (014), Ctrl+click on a folder changes the current tab's folder, as a plain click does.** Expected (task 016 Scope 2): Ctrl+click opens the folder in a **new tab behind**, Ctrl+Shift+click in a new tab in front, middle click behind, as in the list, the tree and on the segments.

The code in `FolderPopup::eventFilter` looks as if it maps the modifiers (`openInFor`), so the cause is somewhere else: find it with real input (for example the modifiers of a mouse event in a `Qt::Popup` while it has the keyboard grab, the search field holding the focus, the `clicked` connection, the press arriving at another widget, or the popup closing before the release). Reproduce with injected real input (`SendInput` of Ctrl down + click, as `click-probe` does), not only with events sent inside DUO.

## Scope
1. Find and fix the cause. Ctrl+click, Ctrl+Shift+click and middle click on a drop-down item open a new tab (behind / in front / behind); a plain click and Enter go there in the current tab. The popup closes after any of them.
2. Check the same for the other popups that list places: the « hidden-segments menu and the "All tabs" list (there Ctrl+click on a tab simply activates it; nothing new to open). Fix the « menu if it has the same problem.
3. Add the drop-down and « cases to `click-probe` (all three modifiers and the middle button, with real injected input).
4. Nothing else changes.

## Acceptance criteria
1. Cause in the report.
2. `click-probe` cases for the drop-down and « pass with real injected input.
3. CI green on Windows and Linux with test totals and no "not ok" line (macOS if a hosted runner is available); 0 warnings.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Open the list of folders with the small arrow › in the address. Ctrl+click a folder: it opens in a new tab behind, and the current tab stays where it was. Try the middle button and Ctrl+Shift+click too.

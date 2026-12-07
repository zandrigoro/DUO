# 016-fix-2: keep the folder drop-down open after opening a tab behind

Status: done (PR #40, accepted 2026-12-07)
Fixes: task 016 (author's request after the manual check of 016-fix-1).
Branch: start `task/016-fix-2` from `main` **after PR #38 is merged** (it holds 016-fix-1), and open a new pull request `016-fix-2: Keep the folder drop-down open after opening a tab behind`.

## Problem
The author wants to open **several** folders from one drop-down in background tabs. Now the drop-down closes after every Ctrl+click, so he has to open it again for each folder.

## Decision (author, 2026-12-07)
A click that **opens a tab behind** keeps the list open; a click that takes the user somewhere closes it.

| input on an item | where it opens | the list |
|---|---|---|
| plain click, Enter | current tab | closes (as now) |
| Ctrl+click | new tab behind | **stays open** |
| middle click | new tab behind | **stays open** |
| Ctrl+Shift+click, Shift+middle click | new tab in front | closes (as now) |

## Scope
1. **Folder drop-down of an address segment** (`FolderPopup`): apply the table.
   - While it stays open, the list, the selection, the scroll position and the typed filter do not change.
   - The address bar under it may change only by the tab row getting a new tab; the current tab's folder does not change.
   - Each item already opened in a tab behind **from this open of the list** gets a quiet mark: for example a small painted dot or tick at the right edge in the placeholder (grey) colour. Draw it yourself, not as a font character (startup font scan, see report 016). The mark is forgotten when the list closes.
   - The list closes, as now, with Esc, a click outside it, or a click on its segment again. Check that a click outside does not also do something else (one click closes the list only, as now).
2. **« menu of hidden segments**: the same table (Ctrl+click and middle click keep it open; marks as in 1). If a `QMenu` cannot stay open cleanly after the click (no flicker, no item triggering twice), say so in the report and keep its current behaviour. Do not build a new widget just for this.
3. **"All tabs" list**: no change (it switches tabs; nothing opens behind).
4. Nothing else changes. The tab list ▾ button stays as it is (author decision).

## Acceptance criteria
1. `click-probe` popup cases updated to the table:
   - Ctrl+click and middle click: new tab behind and the popup **still open**.
   - Then a second Ctrl+click on another item in the same open popup gives a second tab behind (the case "two folders from one open").
   - The other modes are unchanged: plain click and Ctrl+Shift close the popup.
   - Use real injected input, for the drop-down (left and right pane) and for « (if point 2 was done).
2. Esc and a click outside close the popup after a Ctrl+click. Covered by `click-probe` or by a test.
3. The startup-probe median is the same as `main` (± noise, alternated runs). The mark must not add a font scan.
4. The report states whether the « menu was changed. If it was not, it says why.
5. CI is green on Windows and Linux with test totals and no "not ok" line (and on macOS if a hosted runner is available). 0 warnings.
6. No new UI text. If you add any, it goes into `duo_uk.ts` (0 unfinished).

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
click-probe build\src\app\Release\duo.exe
startup-probe --warm-only --runs 9   (alternate with main)
```

## Manual checks for the author
1. Open the folder list with the arrow › in the address. Ctrl+click three folders one after another. The list stays open, the three folders get a small mark, and three new tabs appear behind. The current folder does not change.
2. Press Esc: the list closes. Open it again: there are no marks.
3. A plain click on a folder still goes there and closes the list. Ctrl+Shift+click opens the folder in front and closes the list.
4. The same in the « menu (if the report says it was changed).

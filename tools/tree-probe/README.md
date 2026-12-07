# tree-probe (Windows only)

Measures the folder tree of DUO (task 012): following a deep folder at start, expanding a
folder with many subfolders (time, UI-thread stalls, memory), and Page Down scrolling in the
tree; and (task 014) the drop-down of an address segment whose folder has many subfolders.
It is a test tool, not part of DUO.

**Do not use the PC while it runs (about 30 s).**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\tree-probe\Release\tree-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--folders N` (default 10000): subfolders of the big folder; `--depth N` (default 30):
levels of the deep chain; `--work DIR` (default `%TEMP%\duo-tree-probe`, deleted at the start
and at the end); `--keep`: do not delete the work folder at the end.

## What it does

1. Creates `work\tree\big` with N subfolders, `work\tree\small\a`, and a chain
   `work\deep\d0\...\d29` with a sibling folder at each level.
2. Run 1: starts DUO with `--tree --left work\tree --right work\empty` and the environment
   variables `DUO_TREE_PROBE` (a log file) and `DUO_TREE_PROBE_EXPAND` (`work\tree\big`).
   DUO (`src/app/tree_probe.cpp`) logs when the roots are ready and when the start folder is
   followed and painted, then expands the start folder, waits 1 s, writes a memory point,
   expands `big` as a click on its arrow does, logs when its children are read and painted,
   writes a second memory point after 1 s, then presses Page Down in the tree every 16 ms
   for 5 s and times each frame (key plus repaint), and quits.
3. Run 2: starts DUO with `--tree --left <the deep folder>`; DUO logs when the folder is
   followed and painted and quits.
4. Run 3 (task 014): starts DUO with `--tree --left work\tree\big` and
   `DUO_TREE_PROBE_DROPDOWN=1`. When the start folder is followed, DUO waits 1 s and presses
   the arrow after the last address segment (the drop-down of `big`, N folders), logs when
   the popup list is painted with the folders, then types `9` three times into the search
   field, 0.7 s apart, and logs when the list is painted after each letter.
5. Meanwhile a thread of the probe sends `WM_NULL` to the DUO window about every 1 ms and
   records how long each answer takes (a UI-thread stall), as list-probe does.
6. Prints: follow times and the longest stall; expand to children read / shown, the longest
   stall from the expand until 0.5 s after the children are shown, the memory added (private
   bytes and working set); the Page Down frames (count, over 16 ms, over 33 ms, median,
   longest) and the longest stall while scrolling; for the drop-down: (f) click to list shown,
   (g) the longest stall from the click until 0.5 s after the list is shown, (h) for each
   filter letter: the rows left, key to list updated and the longest stall until 0.5 s after.

With `DUO_TREE_PROBE_GRAB=<file.png>` set as well, DUO maximizes its window before the expand
and saves a picture of its left pane right after the expand, while `big` is still being read
(the "…" node). That run's numbers are not comparable (the window is maximized during it).

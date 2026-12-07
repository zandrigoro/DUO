# list-probe (Windows only)

Measures the DUO file list with a large folder (tasks 008 and 009): time to the first rows and
to the full list, UI-thread stalls while reading, sorting and switching the view mode, scroll
frame times and memory, in the table view and in the icon view. It is a test tool, not part of
DUO.

**Do not use the PC while it runs (about 1 minute, plus about 40 s to create the test folder).**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\list-probe\Release\list-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--files N` (default 100000) and `--folders N` (default 1000): size of the test folder;
`--work DIR` (default `%TEMP%\duo-list-probe`); `--folder DIR`: use an existing folder instead
of creating one (it is never deleted); `--keep`: do not delete the created folder at the end;
`--only table` or `--only icons`: run only that main run.
`--all-columns`: the table run starts DUO with `--all-columns` (every table column shown,
task 011).
`--enter` (task 013): DUO starts in the parent of the test folder; when that list is ready
(plus 1 s) DUO focuses the test folder and sends Enter to the list (environment variable
`DUO_LIST_PROBE_ENTER` = the folder's name), so the folder is opened by the navigation code.
Times (a) and (b) and stall (c) are then counted from that Enter press.
`--refresh` (task 015): only the refresh run below (no baseline, no sorts or scrolling).
`--tabs N` (task 016): only the tab switching run below, with N tabs in each pane.

## The tab switching run (`--tabs N`, task 016)

DUO starts with the test folder in the left pane, `--tabs N` and `DUO_LIST_PROBE_TABS` set. With
`--tabs N` each pane has N tabs: the even ones (1st, 3rd, ...) show the start folder, the odd
ones its parent folder (here the small work folder). When the list is shown (plus 2 s), DUO
clicks the 2nd tab (small folder) and the 1st tab (the test folder) in turn on the tab row,
10 clicks, 700 ms apart. Each is timed from the click to the new tab's complete list painted;
the probe prints that time, the rows shown, and the longest UI-thread stall from the click
until 500 ms after the paint. The first switch to the small folder reads it; every switch
after that shows the tab's kept listing at once and reads the folder again in the background.

## The refresh run (`--refresh`, task 015)

DUO starts with the test folder in the left pane as a table and `DUO_LIST_PROBE_REFRESH` set.
When the list is shown (plus 2 s), DUO scrolls the table to the middle, focuses the row there
and clicks its refresh button (↻); the probe prints the time from the click to the re-read
being merged and painted, and the longest UI-thread stall from the click until 500 ms after.
Then the probe creates 1,000 empty files `probe-new-N.txt` in the folder (from its own
process, as any other program would), waits until DUO's list shows them, and deletes them
again. For each step it prints the time from the last file to the list showing the right row
count, how many row changes DUO showed, the longest UI-thread stall from the first file until
500 ms after the list was right, and the scroll position and focused row at that moment (they
should be the ones from before). DUO logs every change of its rows (`rows <count> scroll
<value> focused <name>`). The probe ends DUO.

## What it does

1. Creates `N` empty files `fileI.txt` and `N` subfolders `folderI` in `work\folder`.
2. Baseline: starts DUO with an empty folder in both panes and reads its memory.
3. Two main runs: the left pane starts as a table (`--left <test folder>`), then as icons
   (`--left <test folder> --left-view icons`). Each time the environment variable
   `DUO_LIST_PROBE` is set to a log file. With this variable DUO (`src/app/list_probe.cpp`)
   writes timestamps to the log and drives the list by itself, in the view it started with:
   - first rows (tiles) painted, full list painted (after the reading finished);
   - one second later: memory point; then six sorts (Name descending, Name ascending,
     Size ascending and descending, Modified ascending and descending), 700 ms apart, each
     timed from the click to the repainted list. In the table they are header clicks; the
     icon view has no header, so there the same sorts go to Core directly;
   - two presses of the pane's view mode button (to the other mode and back), 700 ms apart,
     each timed from the click to the repainted list of the new mode;
   - Page Down every 16 ms for 5 s, then the scrollbar handle dragged from top to bottom in
     5 s; each frame (key or move plus repaint) is timed on the UI thread;
   - then DUO quits. Without the variable DUO does none of this.
4. Meanwhile a thread of the probe sends `WM_NULL` to the DUO window about every 1 ms
   (`SendMessageTimeout`) and records how long each answer takes. A long answer is a UI-thread
   stall. The longest stall is reported for the reading phase, for each sort and each view
   mode switch (from the click until 500 ms after the repaint, so later work such as a delayed
   layout is counted), and for each scroll phase.
5. Prints:
   - (a) start to first rows visible, (b) start to full list visible;
   - (c) the longest UI-thread stall while reading;
   - each sort: click to painted (sort part, paint part) and the longest stall;
   - each view mode switch: click to painted (click part, paint part) and the longest stall;
   - (d) scroll frames: count, over 16 ms, over 33 ms, median, longest;
   - (e) private bytes and working set with the list open, and the baseline.
6. Deletes the created test folder (unless `--keep` or `--folder`).

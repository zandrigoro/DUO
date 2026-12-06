# list-probe (Windows only)

Measures the DUO file list with a large folder (task 008): time to the first rows and to the
full list, UI-thread stalls while reading and sorting, scroll frame times and memory. It is a
test tool, not part of DUO.

**Do not use the PC while it runs (about 30 s, plus about 35 s to create the test folder).**

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\list-probe\Release\list-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--files N` (default 100000) and `--folders N` (default 1000): size of the test folder;
`--work DIR` (default `%TEMP%\duo-list-probe`); `--folder DIR`: use an existing folder instead
of creating one (it is never deleted); `--keep`: do not delete the created folder at the end.

## What it does

1. Creates `N` empty files `fileI.txt` and `N` subfolders `folderI` in `work\folder`.
2. Baseline: starts DUO with an empty folder in both panes and reads its memory.
3. Main run: starts DUO with `--left <test folder>` and the environment variable
   `DUO_LIST_PROBE` set to a log file. With this variable DUO (`src/app/list_probe.cpp`)
   writes timestamps to the log and drives the list by itself:
   - first rows painted, full list painted (after the reading finished);
   - one second later: memory point; then six header clicks (Name descending, Name ascending,
     Size ascending and descending, Modified ascending and descending), 700 ms apart, each
     timed from the click to the repainted list;
   - Page Down every 16 ms for 5 s, then the scrollbar handle dragged from top to bottom in
     5 s; each frame (key or move plus repaint) is timed on the UI thread;
   - then DUO quits. Without the variable DUO does none of this.
4. Meanwhile a thread of the probe sends `WM_NULL` to the DUO window about every 1 ms
   (`SendMessageTimeout`) and records how long each answer takes. A long answer is a UI-thread
   stall. The longest stall is reported for the reading phase, for each sort and for each
   scroll phase.
5. Prints:
   - (a) start to first rows visible, (b) start to full list visible;
   - (c) the longest UI-thread stall while reading;
   - each sort: click to painted (sort part, paint part) and the longest stall;
   - (d) scroll frames: count, over 16 ms, over 33 ms, median, longest;
   - (e) private bytes and working set with the list open, and the baseline.
6. Deletes the created test folder (unless `--keep` or `--folder`).

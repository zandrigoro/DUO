# DUO

**A fast, simple two-pane file manager for Windows, macOS and Linux.**

[![CI](https://github.com/zandrigoro/DUO/actions/workflows/ci.yml/badge.svg)](https://github.com/zandrigoro/DUO/actions/workflows/ci.yml)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)
![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
![C++20 / Qt 6](https://img.shields.io/badge/C%2B%2B20-Qt%206-41cd52)

> **Early development.** DUO can already browse folders, but it cannot copy, move or delete
> files yet. There are no releases. Build it from source if you want to try it.

![DUO: two panes with tabs, dark theme](docs/screenshots/readme/duo-two-panes-tabs-dark.png)

<sub>An early build with the Ukrainian interface. The top rows are placeholders for features that are still to come.</sub>

## Why DUO

DUO is built around three things:

- **Convenience.** You get two panes side by side, tabs in each pane, and a clickable path bar. Hotkeys work in any keyboard layout because they are bound to physical keys.
- **Speed.** It starts in under 0.3 seconds (warm start), scrolls folders of 100,000 files smoothly and redraws without lag while you resize the window. Every change is measured before it is accepted.
- **Simplicity.** Nothing changes on its own, and nothing is sent anywhere: no telemetry, no hidden network calls.

## What works today

- Two panes: side by side, one above the other, or one pane, and you can swap them.
- A file list in table or icon view. It sorts names in natural order and has a column chooser and a show hidden files setting.
- A folder tree in each pane.
- Navigation: back, forward, up, an editable address, and path segments with folder drop-downs.
- A history of visited places from both panes, with search. The address bar suggests places from it as you type.
- Folders refresh live, and if a folder disappears, DUO moves to the nearest folder that still exists.
- Tabs in both panes:
  - new, close, and reopen closed tabs (Ctrl+Shift+T);
  - duplicate a tab to the other pane;
  - open folders in a background tab with the middle mouse button (in the tree and the path bar also with Ctrl+click);
  - an "All tabs" list with search.
- Selection of several items with the mouse (Ctrl, Shift, a rubber band) and the keys (Space, Ctrl+A, Ctrl+Shift+A to invert). The status line shows the count and the size.
- Copy (F5) and move (F6) through a transfer queue: progress, pause and cancel; safe writes through a temporary file; one clear question when files with the same names differ, with the outcome of each choice shown in numbers; replaced files go to the Recycle Bin; a short result line with details. With the same folder in both panes F5 makes a copy next to the original.
- Delete to the Recycle Bin (Delete), or for good after a question (Shift+Delete); rename in place (F2); new folder (F7).
- Select several items: Ctrl+click, Shift+click, a rubber band, Space, Ctrl+A, invert (Ctrl+Shift+A); the count and size in the pane status line.
- A calm transfer panel: it opens by itself only for a question; the status bar shows progress and says in one line what happened and why.
- Undo and redo of file actions (Ctrl+Z / Ctrl+Y, 50 steps): copies go to the Recycle Bin, moved files go back, deleted files come back from the Recycle Bin.
- Copy, cut and paste files with Ctrl+C / Ctrl+X / Ctrl+V, also with Explorer and other file managers; "Copy as…" copies names and paths.
- Enter or a double-click opens a file in its program; "New file" (text, Markdown, any name) with Shift+F4.
- Large and unusual cases stay safe: 100,000 files do not freeze the window, nothing is deleted for good without a question (also when a file does not fit in the Recycle Bin), long paths and names a disk cannot hold are handled.
- Files that are only in OneDrive (or another cloud) are not downloaded while counting; the status bar says when they are downloaded. On macOS copies keep Finder tags; on Linux and macOS copies use the fast copy of the disk.
- Drag and drop between the panes, onto folders, tabs, the folder tree and the address bar, and to and from Explorer and other programs (Ctrl copies, Shift moves).
- The workspace is saved: tabs, views, the tree and the window come back after a restart. Saving history can be turned off.
- Status bar lines written as plain sentences ("Copied 137 of 250 files from “Photos” to “Archive”: the other 113 are already there").
- New file by typing its name in the pane (Shift+F7; the extension you type decides the type, with system templates such as .docx); change only the extension with Shift+F2 or a slow click on the Ext column.
- Closing DUO during a copy asks first; the copy stops cleanly, nothing half-written is left.
- Search (Ctrl+F): typing filters the folder at once; the "in subfolders" tick (Ins) lists matches from all subfolders in the same tab, with a Folder column, ready to copy, move or delete.
- Filters by any column (Filters ▾): extensions, folders and attributes with counts, size and date groups or your own range; chips next to the search field.
- Viewer (F3 or View): the other pane shows the picture, text or folder under the cursor as you move; even a 2 GB log opens at once.
- English and Ukrainian interface. Start with `--lang en` (or `DUO_LANG=en`) for English on a Ukrainian system.

The plan for the first release (more file operations, drag and drop, search,
a viewer, settings) is in [docs/ROADMAP.md](docs/ROADMAP.md).

## Building

You need a C++20 compiler, CMake 3.22+ and Qt 6.12. Short version:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<path to Qt 6.12>
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Step-by-step instructions for each system are in [docs/BUILDING.md](docs/BUILDING.md).

## How DUO is made

DUO is written from scratch with AI coding agents (Claude Code), led by its author:

- A *manager* session turns the plan into small tasks ([tasks/](tasks)).
- A *worker* session does one task per pull request and writes a report with measurements and screenshots ([reports/](reports)).
- The manager reviews every pull request against the task and CI on all three systems. The author checks the result by hand and makes the decisions.

So every feature has a written task, a report and a recorded decision. The process is described in
[docs/WORKFLOW.md](docs/WORKFLOW.md), and the decisions are in [docs/DECISIONS.md](docs/DECISIONS.md).

## Repository layout

| Folder | What is in it |
|---|---|
| `src/core` | Logic and state. A library that uses Qt Core only, with no UI. |
| `src/app` | The `duo` program (Qt Widgets). |
| `tests` | Qt Test tests for Core. |
| `translations` | Translation files (`.ts`). |
| `tools` | Measurement tools for startup, resize, scrolling and clicks. They are not part of the app. |
| `docs` | Spec, roadmap, decisions, workflow and screenshots. |
| `tasks`, `reports` | One task and one report per piece of work. |

## License

DUO is free software under the [GNU General Public License v3.0](LICENSE).
It uses [Qt](https://www.qt.io/) under the LGPLv3.

# Roadmap

Source: inventory section 14. Order inside "Core" is the order of work. Each item becomes one or more tasks.
Statuses: [ ] not started, [~] in progress, [x] done.

## Core (first release)
Stack change 2026-12-06: Avalonia replaced by Qt 6 Widgets (C++). Items C0-C2 were done on Avalonia (tasks 001-003) and are redone on Qt.
- [x] C0 Solution skeleton on Qt: CMake, Core (Qt Core only), App (Qt Widgets), Tests, CI on three OS, translations; live resize and startup measured (task 005, done)
- [x] C1 Core state model: workspace, tab set, tab, target; folder contract; Platform layer interfaces (port of task 002 ideas, task 006, done)
- [x] C2 Window shell: two panes, three modes chosen by the user only, swap, themes, window layout per SPEC section 5, minimum window 780x560 (port of task 003 ideas, task 007, done)
- [x] C3 File list: table and icon views, base columns, hidden files, virtualized list (100k rows smooth), base tree (task 008 table view, done; task 009 icon view, done; task 010 resize frame cost and live tile reflow, done; task 011 column chooser, Created/Accessed/Attributes, minimum column widths, done; task 012 base folder tree, done; tree buttons, filter and context menu in later tasks)
- [x] C4 Navigation: back/forward/up, address bar with segments, vanished-folder recovery, "navigation always in the current tab", refresh of local folders (task 013 open folders, back/forward/up, editable address, done; task 014 address segments with folder drop-downs, done; task 015 refresh, watching local folders and vanished-folder recovery, done; task 018 history journal (both panes, kept between runs), done)
- [x] C5 Tabs: in both panes, new/close/reopen (Ctrl+Shift+T), duplicate to the other pane, scroll and "All tabs" menu; one workspace; restore after restart (task 016 tabs in both panes, done; 016-fix-2 keep the folder drop-down open after Ctrl+click, done; task 017 save the workspace, closed tabs and settings to disk, done)
- [x] C6 Transfer queue and file operations: copy, move, delete to trash, rename; conflicts shown in the task row; multi-level Ctrl+Z; "New" (folder, txt); "Copy as..."; base selection (task 020 queue, copy and move: done; 021 transfer panel: done; 022 delete, rename, new folder: done; 023 selection of several items: done; 024 status bar and results: done; 025 Ctrl+Z / Ctrl+Y: done; 026 clipboard and "Copy as…": done; 027 opening files in their program and "New file": done; 028 hardening part 1 (no freeze on 100k items, Recycle Bin limits, long paths, bad names): done; 029 hardening part 2 (cloud-only files, macOS metadata, fast copies, paste of 100k): done; 030 status rows polish: done)
- [x] C7 Drag and drop: between panes, from and to other programs (effect Copy/Move, Ctrl/Shift, live highlight, tree node and tab hover expand) (task 031 panes, folders and other programs: done; 032 tabs, tree, address segments, auto-scroll: done; 033 polish batch: done)
- [x] 034 Crash on quit, new file by its name (Shift+F7), change the extension (Shift+F2)
- [x] C8 Search: per-pane search row (Ctrl+F): live name filter in the folder; the "in subfolders" tick (Ins) shows matches from all subfolders in the same tab as a normal list with a Folder column (scan, no index); filters by any column (lists, size and date groups plus own range), chips; approved mockup docs/design/mockups/search.html. Task 035 (filter + subfolders, done), task 036 (filter menu, done). Saved later as a dynamic tab, the base of disk cleanup
- [x] C9 Viewer: "View" button (F3) on the action bar, the neighbour pane shows pictures, text (big files in parts, encodings), folders (opened in the neighbour tab) and a file card; approved mockup docs/design/mockups/viewer.html (task 037, done). Full-screen picture, PDF and Office later
- [ ] C10 Foundation: localization (English, Ukrainian), flat settings, default hotkeys by physical key, menu, command catalog

## Wave 2
Pinned tabs, tab colors, tab sets, several workspaces, bookmarks, history, collections, tags, comments, index and content search, ZIP, duplicates, folder compare, bulk rename, PDF/Office viewer, metadata columns, command palette, thumbnails, cloud folders as regular, single instance.

## Wave 3
FTP/SFTP, folder sync, file content compare, update check.
Disk cleanup (author's idea, 2026-12-11; after the core functions): what takes the space, like WizTree (folder sizes, a map of the disk, the biggest files and folders, by type), and candidates to remove (temporary files, caches, old downloads, duplicates of Wave 2). The user reviews a list; everything goes to the Trash, nothing is removed by itself. Fast scan of NTFS (reading the MFT, as WizTree does) needs administrator rights: decide then. Built on the search tab of C8 (author): a search tab is a live list ("dynamic tab") that can be sorted by size, filtered by size, age and type, refreshed and saved, so "files over 1 GB", "downloads older than a year" are just saved search tabs; the cleanup view adds the map and the candidates on top.

## Later
Everything marked "Later" in the inventory rows.

## Open checks on the stack (do early, see docs/DECISIONS.md)
Windows 11 style marks drawn from "Segoe Fluent Icons" (check box ticks, combo and spin arrows) are invisible because of the 005-fix-2 placeholder font: decide before the first dialog with check boxes (task 011 menu draws its own tick), Linux (X11, Wayland, NVIDIA), macOS, manual drag-and-drop checklist, window freeze while Explorer copies after a drop, ReadyToRun build, 150% scale, Windows 11 snap layouts with a custom title bar, taskbar progress (own code in Platform layer), accessibility roles for file list and tabs, live resize without lag on Windows (task 005 measures it). Avalonia-only items are obsolete.

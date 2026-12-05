# Roadmap

Source: inventory section 14. Order inside "Core" is the order of work. Each item becomes one or more tasks.
Statuses: [ ] not started, [~] in progress, [x] done.

## Core (first release)
- [x] C0 Solution skeleton: Core, App (Avalonia 12), Tests, CI on three OS (task 001, done)
- [x] C1 Core state model: workspace, tab set, tab, target; folder contract; Platform layer interfaces with a Windows/Linux/macOS stub each (task 002), done
- [~] C2 Window shell: two panes, three modes (side by side, stacked, one), swap panes, themes (Light/Dark/System), window layout per SPEC section 5, minimum window 780x560 (task 003)
- [ ] C3 File list: table and icon views, base columns, hidden files, virtualized list (100k rows smooth), base tree
- [ ] C4 Navigation: back/forward/up, address bar with segments, vanished-folder recovery, "navigation always in the current tab", refresh of local folders
- [ ] C5 Tabs: in both panes, new/close/reopen (Ctrl+Shift+T), duplicate to the other pane, scroll and "All tabs" menu; one workspace; restore after restart
- [ ] C6 Transfer queue and file operations: copy, move, delete to trash, rename; conflicts shown in the task row; multi-level Ctrl+Z; "New" (folder, txt); "Copy as..."; base selection
- [ ] C7 Drag and drop: between panes, from and to other programs (effect Copy/Move, Ctrl/Shift, live highlight, tree node and tab hover expand)
- [ ] C8 Search: live name filter; recursive search in a search tab (scan, no index); per-pane
- [ ] C9 Viewer: "View" button in the neighbour pane, images and text
- [ ] C10 Foundation: localization (English, Ukrainian), flat settings, default hotkeys by physical key, menu, command catalog

## Wave 2
Pinned tabs, tab colors, tab sets, several workspaces, bookmarks, history, collections, tags, comments, index and content search, ZIP, duplicates, folder compare, bulk rename, PDF/Office viewer, metadata columns, command palette, thumbnails, cloud folders as regular, single instance.

## Wave 3
FTP/SFTP, folder sync, file content compare, update check.

## Later
Everything marked "Later" in the inventory rows.

## Open checks on Avalonia (do early, see docs/DECISIONS.md)
Linux (X11, Wayland, NVIDIA), macOS, manual drag-and-drop checklist, window freeze while Explorer copies after a drop, ReadyToRun build, 150% scale, Windows 11 snap layouts with a custom title bar, taskbar progress (own code in Platform layer), accessibility roles for file list and tabs, content lag during live resize on Windows (task 004, must be fixed).

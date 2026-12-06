# 006: Core state model and Platform layer interfaces (C++ / Qt Core)

Status: todo
Roadmap item: C1 (Qt)
Depends on: 005 (merged)

## Goal
The skeleton of DUO's logic in `src/core`, with no UI: the typed model of workspace, tab set, tab and target; the "folder contract"; the single target comparison; per-tab history; the Platform layer interfaces with a basic local implementation. Everything covered by Qt Tests that run on Windows, macOS and Linux.

This is a **port of the ideas of task 002** (C#, accepted earlier, see `tasks/002-core-state-model.md` and `reports/002.md`; the code is in git history before commit `fecb64e`, e.g. `git show 9d0b9ef:src/Core/Targets/TargetComparer.cs`). Port the design and the tests' intent, not the code. Where 002's report lists a decision (below), keep it.

## Context
Terms (SPEC section 2): hierarchy **workspace -> tab set -> tab -> target**. A tab set is a named group of tabs of one pane.

Requirements from the inventory (unchanged from task 002):
1. A tab = **target** (what is shown) + **view state** (mode, sorting, columns, scroll, selection, tree). The target is **typed data** (kind and parameters), never a string with separators; no `archive|key` paths; no `IsArchive`/`IsSearch` flags in the pane.
2. Target kinds: folder, search, collection (open in a pane) and external: file, application, URL (a click launches it, the pane does not change).
3. One **folder contract**: every source (folder, archive, server, cloud, search result, collection, later Trash/Recent/by tag) is the same for the pane: a list of objects that can be read, refreshed and, if allowed, changed; it says what is allowed (create, rename, delete, write). New kinds are added without changing the pane.
4. **Target comparison**: one function in Core decides target equality: case sensitivity per OS/disk, trailing separators, `.`/`..`, Unicode NFC, symbolic links (optional resolving mode). Several tabs with the same path are allowed (`docs/DECISIONS.md`); the function is for equality (history, restore).
5. An **unavailable target** does not destroy the tab: target and view state stay, the tab is marked unavailable with a reason and actions Retry, Find, Up as data. No dialogs.
6. Each tab has its own back/forward **history of targets**, memory only.
7. Platform layer (SPEC section 4): Trash, open with default app, file icons, drives/volumes, credential store, file identity, cloud file state, attributes, shell integration. No direct system calls outside this layer.

Decisions kept from task 002's report:
- A `PaneState` (left, right) sits between `Workspace` and `TabSet`.
- Extension point for sources: a provider interface + registry.
- `ViewState` is not changed by navigation (that rule belongs to C4).
- Comparison: default mode never touches the disk; a resolving mode follows links in every segment and catches loops. Case rule is pluggable per path (default: insensitive on Windows and macOS, sensitive on Linux); asking the disk is later.
- Search target = root path + query; collection = id (UUID); application = path + arguments; URL = canonical `QUrl` form (scheme and host case ignored, path case kept).
- External targets cannot be navigated to in a tab.
- Platform stubs fail loudly ("<feature> is not implemented yet on <OS>"), never silently.

## Scope
1. `src/core` (Qt Core only, C++20; namespace `duo::core`):
   - `model/`: `Target` (a closed set of six kinds, e.g. `std::variant` of small structs, with a kind accessor and `isExternal()`), `ViewState`, `Tab`, `TabSet`, `PaneState`, `Workspace`, `TargetAvailability`. Value types or clearly owned; no UI types.
   - JSON round-trip with `QJsonDocument`/`QJsonObject`: a `"kind"` discriminator plus separate typed fields. Do **not** save to disk yet.
   - `folders/`: `FolderSource` interface (the contract: target, capabilities, read, refresh), `FolderItem`, `FolderCapabilities`, `FolderReadResult` (items, or unavailable with a reason; a missing folder is a result, not an exception for the caller), provider interface + registry. One implementation: `LocalFolderSource` reading a local directory **off the UI thread** and cancellable (use `QFuture`/`QPromise`/`QThreadPool` from Qt Core; no Qt Concurrent unless the report explains why).
   - `targets/`: `TargetComparer` (the only equality decision for targets and paths) and `TabHistory`.
   - `platform/`: one header per interface from item 7, `PlatformServices` that picks the implementation per OS at startup. Implement now: **volumes list** (`QStorageInfo`) and **file attributes** (directory, hidden, read-only, symlink via `QFileInfo`; Windows-only attributes such as system/archive through a Windows implementation file in `platform/windows/`). Everything else: explicit not-implemented stubs per OS.
2. Tests (`tests/`, Qt Test, one test program per area is fine; keep `-o -,tap` and `WIN32_EXECUTABLE OFF` as in 005's notes): JSON round-trip for a tab with each of the six kinds and for a whole workspace; JSON shape; comparison (trailing separators, `.`/`..`, case rule per OS, NFC vs NFD, each kind, a symbolic link and a link loop where the OS allows; OS-specific cases use `QSKIP` elsewhere); tab history (back, forward, new navigation cuts forward, same target adds nothing); unavailable tab keeps view state and exposes Retry/Find/Up; `LocalFolderSource` on a `QTemporaryDir` (files and subfolders, refresh, cancellation, missing folder = unavailable result); registry with a fake extra source kind; volumes, attributes, stubs.
3. `src/app` unchanged except what is needed to keep building.

## Out of scope
Any UI, saving to disk, transfer queue, file operations, search, archives, drag and drop, command catalog, SQLite.

## Acceptance criteria
1. `duo_core` still links Qt6::Core only (`target_link_libraries`), no Gui/Widgets includes in `src/core` (grep).
2. A `Tab` with each of the six target kinds round-trips through JSON with an equal result (test).
3. Target kind and parameters are typed fields, never parsed from a string (review).
4. `TargetComparer` is the only place deciding target/path equality: grep for `compare(`, `Qt::CaseInsensitive`, `QString::operator==` on paths etc. in `src/core` shows no other path equality logic.
5. Unavailable target: view state unchanged, Retry/Find/Up exposed as data (test).
6. `TabHistory` back/forward/cut-off (test).
7. `LocalFolderSource`: lists files and subfolders, cancellation works **in the middle** of a large listing (e.g. 20 000 files), missing directory = unavailable result (tests).
8. All Platform interfaces exist; volumes and attributes work on each OS; other members are explicit not-implemented stubs (review + tests).
9. CI green on Windows, macOS, Linux with the test totals in the log; build 0 warnings (warnings are errors).
10. No new third-party libraries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
None (no visible change).

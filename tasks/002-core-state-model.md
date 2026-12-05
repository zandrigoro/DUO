# 002: Core state model and Platform layer interfaces

Status: review
Roadmap item: C1

## Goal
The skeleton of DUO's logic in `Core`, with no UI: the typed model of workspace, tab set, tab and target; the "folder contract"; target comparison; the Platform layer interfaces with a basic local implementation. Everything covered by tests that run on Windows, macOS and Linux.

## Context
Terms (SPEC section 2): hierarchy **workspace -> tab set -> tab -> target**. A workspace is the top level; a tab set is a named group of tabs of one pane; a tab is one target.

Decisions from the inventory (quoted, these are requirements):
1. A tab = **target** (what is shown) + **view state** (how it is shown: mode, sorting, columns, scroll, selection, tree). The target is stored as **typed data** (kind and parameters), never as a string with separators. No "XML inside XML". No path like `archive|key`. No separate `IsArchive`/`IsSearch` flags in the pane.
2. Target kinds: folder, search, collection (these open in a pane) and external: file, application, URL. An external target on a tab works like a shortcut: a click launches it and does not change the pane.
3. One **folder contract**: folder, archive, "file contents", server, cloud, search result and collection are the same for the pane: a list of objects that can be read, refreshed and, if allowed, changed. Sources plug into the contract; the pane never asks "is this an archive or a server?". New kinds (Trash, Recent, by tag) must be addable without changing the pane. The contract also says whether creating objects is allowed.
4. **Target comparison** (used by the rule "do not open a folder twice" is NOT in force: several tabs with the same path are allowed, see `docs/DECISIONS.md`; the function is still needed for equality, e.g. tab restore and history): one function in Core with tests: case sensitivity depends on OS and disk, trailing separators, symbolic links. No copies of this logic elsewhere.
5. An **unavailable target** (folder missing, disk unplugged, server offline) does not destroy the tab. The tab keeps its target and view state and is marked "unavailable" with actions Retry, Find, Up. No message dialogs. Position and settings are not lost.
6. Each tab has its own back/forward **history of targets** (not only paths), in memory only, not saved between runs.
7. Platform layer (SPEC section 4): everything OS-specific behind one interface set: Trash, open with default app, file icons, drives and volumes list, credential store, file identity, cloud file state, attributes, shell integration. No direct system calls outside this layer.

## Scope
1. `src/Core/Model`: `Workspace`, `TabSet`, `Tab`, `ViewState` (mode, sort, columns, scroll position, selection, tree state as plain data), and a `Target` hierarchy or union covering the six kinds above. Immutable or clearly-owned types; no UI types; JSON-serializable (use `System.Text.Json`, source of truth for later restore, but do **not** implement saving to disk yet).
2. `src/Core/Folders`: `IFolderSource` (the folder contract): read list of `FolderItem`, refresh, `Capabilities` (can create / rename / delete / etc.). Implement **one** source: `LocalFolderSource` (reads a local directory, async, cancellable). Do not implement archive, server, cloud, search or collection sources: only leave the extension point.
3. `src/Core/Targets`: `TargetComparer` (the single comparison function) and `TabHistory` (back/forward over targets).
4. `src/Core/Platform`: interfaces for the Platform layer listed in item 7 (small, one file each), plus `PlatformServices` that picks the implementation at startup. Implement only what is trivial and testable now: **drives/volumes list** and **file attributes** for the current OS using .NET APIs. Everything else: an interface plus a `NotSupported` stub per OS (the stub must say "not implemented yet", not silently do nothing).
5. Tests in `tests/Tests` for: model serialization round-trip; target comparison (case rules per OS, trailing slashes, symbolic link where the OS allows it; mark OS-specific tests so they run only where valid); tab history (back/forward/cut-off); unavailable-target state keeps view state; `LocalFolderSource` on a temp directory (create files in the test, read them, refresh, a missing folder gives an "unavailable" result, not an exception for the caller).
6. Add `global.json` (SDK 10.0.x, `rollForward: latestFeature`) so local builds match CI. Check that CI still passes.

## Out of scope
Any UI, saving to disk, the transfer queue, file operations, search, archives, drag and drop, the command catalog, localization, SQLite.

## Acceptance criteria
1. `src/Core` still has no reference to Avalonia or any UI package.
2. A `Tab` can be created with each of the six target kinds and serialized to JSON and back with equal result (test).
3. The target kind and its parameters are typed properties, not parsed from a string (review of the code).
4. `TargetComparer` is the only place where target equality is decided; no other equality logic for paths exists in Core (grep shows none).
5. An unavailable target leaves the tab's view state unchanged and exposes the actions Retry/Find/Up as data (test).
6. `TabHistory`: back, forward, and new navigation clearing forward entries (test).
7. `LocalFolderSource` lists a temp directory with files and subfolders, supports cancellation, and reports a missing directory as an unavailable result (tests).
8. Platform interfaces exist for all items in the list; drives list and attributes work on the current OS; other members are explicit not-implemented stubs (review).
9. `global.json` exists; CI is green on Windows, macOS and Linux; all tests pass.
10. No new NuGet packages other than test-only ones, unless the report explains why.

## How to verify
```
dotnet build DUO.slnx
dotnet test DUO.slnx
```

## Manual checks for the author
None.

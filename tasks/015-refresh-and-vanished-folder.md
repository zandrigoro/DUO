# 015: Refresh, watching local folders, vanished-folder recovery

Status: done (PR #34, accepted 2026-12-07)
Roadmap item: C4 (Navigation), third part. The history journal ▾ comes later (it needs settings saved to disk, which no task has done yet). Network drives, servers and clouds: later.
Depends on: 014 (PR #33)

## Goal
What the panes show stays true without the user doing anything: a local folder that changes on disk updates its list (and the tree's expanded branches) by itself, without losing the selection or the scroll position. Ctrl+R / F5 and a ↻ button re-read on demand. If the shown folder disappears, the pane moves to the nearest existing parent and says so. State and rules live in Core, OS watching behind the Platform layer. Speed, live resize and startup stay as measured in 008-014.

## Context
- From the author's feature inventory (quoted, these are the rules):
  - "Оновлення" (refresh): "**Principle: the system's notifications are only a hint; the truth is re-reading the folder.** **Local folders** and clouds with a sync client: **watching for changes; on overflow or a watching error: a full re-read**." (Network drives: watching plus polling about every 30 s; servers and API clouds: polling: **later**.) "**Refresh after own operations**" (with C6). "**Ctrl+R and F5 stay**; the **↻ button** and 'updated X ago' go to the **pane status bar** (section 13); **during a long read ↻ becomes ■ 'Stop'**. **Refresh by difference: selection, scrolling and rename are not disturbed.**" ("updated X ago" is for remote folders: later.)
  - "Відновлення зниклої папки" (vanished folder): "If the current folder disappeared, **the nearest existing parent opens**. **Message at the top: 'Папки X більше немає, відкрито Y'.** If the **drive or server** is unavailable (not the folder itself), **do not go to the parent**: show '**Диск недоступний**' and wait until it comes back."
  - Tree (012), point (12): "**expanded local branches are updated on changes**, remote only on expanding or Ctrl+R; **selection and scrolling are not disturbed**."
- SPEC section 5, pane row 6: "Рядок стану панелі: виділення, «вільно X із Y», ▦ ▤ ↻." (↻ next to the existing ▦ button.)
- CLAUDE.md: everything OS-specific behind interfaces in `Core/Platform`; Core may use Qt Core only. Hotkeys by physical key (F5 and Ctrl+R in the 013 key table; R must work in the Ukrainian layout).
- 008: `PaneList` reads on a worker thread with progress; 101,000-object test folder; limits of list-probe. 012: `FolderTreeModel` re-reads a node when expanded again and keeps the expanded children. 013: focus rules after moves.

## Scope
1. **Platform**: a `FolderWatcher` interface (watch one folder, not recursive; signals "changed" and "watching failed / overflow"), one implementation per OS where the OS has a better API than Qt (Windows `ReadDirectoryChangesW` with a sensible buffer; others may use `QFileSystemWatcher` if it is good enough: say what you chose and why). The watcher only says "something changed"; it never edits the list.
2. **Core**:
   - **Refresh by difference**: a re-read of the shown folder (worker thread, as now) is merged into the model: added, removed and changed rows (size, dates, attributes) without a reset; selection, current row and scroll position kept; a renamed item (same file identity where the Platform gives one, else remove + add) keeps its selection. Sort order kept.
   - **Watching**: the active tab's folder of each pane is watched while shown. Change hints are **coalesced** (for example at most one re-read per 300 ms, and a burst of thousands of changes gives one or two re-reads, not thousands). Overflow or watcher error: a full re-read. A pane that is reading does not start a second read; it re-reads once more after it if a hint came meanwhile.
   - **Manual refresh** (Ctrl+R, F5, ↻): a full re-read of the shown folder, by difference. During a read that takes longer than about 300 ms, ↻ shows ■ "Stop", which cancels the read and keeps what was shown before.
   - **Tree**: expanded local nodes are watched too (one watcher per expanded node, at most a sensible number, for example 64; beyond that they are refreshed when expanded again) and updated by difference; selection, expanded branches and scroll kept.
   - **Vanished folder**: when a re-read or a hint shows the shown folder no longer exists, find the nearest existing parent and navigate the **same tab** there (one history entry, as a normal move), focusing the child on the way to the vanished folder if it still exists. If the **volume root** itself is unavailable (drive removed, not ready), do not move: the pane shows "Диск недоступний" and retries quietly (for example every 2 s) until the drive is back, then re-reads.
   - One change notification per real change of what is shown; no notification for a re-read that changed nothing.
3. **App**:
   - ↻ button in the pane status bar, left of ▦ (drawn icon, tooltip "Refresh (Ctrl+R)" / "Оновити (Ctrl+R)"); ■ "Stop" ("Зупинити") during a long read.
   - Ctrl+R and F5 in the key table of 013 (physical keys; R works in the Ukrainian layout).
   - Vanished-folder message: a thin bar at the top of the list area: "Папки X більше немає, відкрито Y" (X = the vanished folder's name, Y = the opened folder's path), with a close ×; it closes on the next navigation in that pane or after about 10 s. "Диск недоступний" uses the existing unavailable-folder text place of 008.
   - Texts through `tr()`, Ukrainian in `duo_uk.ts` with no unfinished entries.
4. **Tests** (Core, real temporary folders plus fake watchers where timing matters): add / remove / change / rename by difference keep selection and current row; a burst of 5,000 created files gives at most 2 re-reads and the final list is exact; overflow gives a full re-read; manual refresh while nothing changed gives no notification; Stop keeps the old list; vanished folder moves to the nearest parent with one history entry and the right focus; volume unavailable does not move and recovers; tree node updated by difference with expanded children kept; the watcher follows the active tab (switching tabs or navigating moves the watch).
5. **Probes**:
   - In the 101,000-object folder shown in the table: create 1,000 files in it from outside (a script or a probe option), then delete them: time from the last file to the list being right, longest UI stall (limit 50 ms), scroll position unchanged.
   - Manual refresh of the 101,000 folder: time and longest stall (limits of 008).
   - resize-probe `--steps 10` with the tree shown, 202 objects: 0 mismatched, frames as `main` the same day. startup-probe warm median as `main` the same day.
6. Keep everything from 005-014.

## Out of scope
Network drives, servers, clouds and polling; "updated X ago"; refresh after own operations (C6); history journal ▾; settings toggle "Automatically refresh remote folders"; recursive watching.

## Acceptance criteria
1. Refresh and recovery rules live in Core; OS watching only in the Platform layer; the window only shows (review).
2. Tests from Scope 4 pass; CI green on Windows, macOS, Linux with test totals and **no "not ok" line**; 0 warnings.
3. Screenshots (Ukrainian UI): ↻ in the status bar; ■ during a long read; the vanished-folder message; "Диск недоступний" (a removed USB stick or a substituted drive, say which).
4. Probe numbers of Scope 5 in the report, within the limits.
5. `duo_uk.ts` has no unfinished entries.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Open a folder in DUO and the same folder in Windows Explorer. In Explorer create, rename and delete a file: DUO shows each change within a moment, and the row you had selected in DUO stays selected.
2. Press Ctrl+R (also with the Ukrainian layout) or F5, or click ↻ at the bottom of the pane: the folder is read again.
3. Open a folder in DUO, then delete that folder in Explorer: DUO goes to its parent and shows "Папки … більше немає, відкрито …".
4. If you have a USB stick: open a folder on it in DUO and pull the stick out: DUO shows "Диск недоступний" and stays; put it back: the folder comes back.

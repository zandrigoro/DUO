# 020: Transfer queue: copy and move between panes

Status: done (PR #55, with fixes 1-12; accepted 2026-12-09)
Roadmap item: C6 (Transfer queue and file operations), first part. Later parts: 021 delete to trash, rename, new folder; 022 multi-level Ctrl+Z / Ctrl+Y; 023 clipboard (Ctrl+C / Ctrl+X / Ctrl+V), "Copy as…", the short "done" notice with "Undo".
Depends on: 019 (PR #52)

## Goal
The user selects files and folders in the active pane and copies (F5) or moves (F6) them into the folder of the other pane. The work runs in a **transfer queue** in Core, in the background: the window never blocks, both panes stay usable. Progress shows in the window status bar ("Передачі" block) and in a non-modal list with pause and cancel. Conflicts never open a modal window: the task waits for a decision in its own row. Files are written safely (temporary file, then publish). State and rules live in Core; OS calls behind the Platform layer. Speed, live resize and startup stay as measured.

## Context
From the author's feature inventory (quoted, these are the rules; section 5 "Copy, move, delete, rename" and section 12 "Background transfer queue"):
- **Queue instead of "busy"**: "a new copy or move becomes a task in the queue and is never dropped; **fast actions (rename, new folder, a move within the same disk) do not go to the queue** and run at once; **panels and commands are never disabled during transfers**."
- "By default tasks run **one by one in the order they were added**." (No setting for parallel work.)
- **Indicator**: "when there are tasks, in the window status bar (the permanent bottom row, shared by both panes) on the right, a block 'Передачі' with the summary of the current task ('Копіювання · 120 файлів → D:\Фото · 45% · 12 МБ/с', with several '+1'); in the state 'Decision needed' the block changes colour and says so; **a click opens a flat non-modal list**; without tasks there is no block, the row stays in place."
- **Task row**: "name ('Копіювання · 120 файлів → D:\Фото'), an overall bar, done of total, speed, time left (after a few seconds of measuring), the current file smaller; buttons **'Пауза/Продовжити', 'Скасувати'**, in the queue **'Вгору'**; at the top of the list **'Скасувати все'**; **the UI updates at most 10 times a second**."
- **Pause**: "stops at the boundary of a data block."
- **Conflicts without modal windows**: "the task goes to the state 'Decision needed', **the rest of the queue keeps working**; in the row the choices **Skip, Replace, Keep both, Other name…, 'Merge' for folders** and **'For all in this task'**; **nothing is replaced without an answer**." Also: "new 'Replace if newer'"; "in the task row the newer and the larger file are highlighted"; "a file and a folder never replace each other."
- **Errors**: "one file's error does not stop the task: the failed ones are collected in the task ('Не вдалося: 3 файли'), actions 'Show reasons' and 'Retry failed'; no separate windows."
- **Finished tasks** "stay until the end of the session (up to 20) with the action 'Show' (open the result in the pane)" and 'Clear'; "no sounds, no pop-ups". (Their "Undo" comes with 022.)
- **No confirmations**: "the question 'Copy N items?' disappears; the protection is Ctrl+Z" (022).
- **Free space**: "before the start we check the free space on the target disk; if it is not enough, the task does not start, in the row 'Недостатньо місця: потрібно X, є Y' and 'Скасувати', no modal window."
- **Exit during transfers**: "one question 'Передачі тривають: Дочекатися / Скасувати й вийти'" (the only allowed exception).
- **Safe publish** (kept from the old code): "a temporary file, a size check, then the swap; temporary files removed on cancel; a move within the same disk is an instant rename". "Stop: what is copied stays, the unfinished file is removed, it shows how much was done."
- **Progress on the app icon** (Windows taskbar, macOS Dock): the overall share. **Later**, not in this task (needs Platform code; note it in the report).
- Tests named in the inventory: "task states (queued, running, paused, decision needed, error, done, cancelled), cancel at any moment without .tmp left, speed of the list and of the updates on 100,000 small files, the UI does not block during transfers."
- Keys (author's decision 2026-12-08, see DECISIONS): **F5 copy, F6 move** to the other pane (physical keys); refresh stays on Ctrl+R and ↻. If the decision card says otherwise, follow DECISIONS.
- Selection in the list already exists (Qt view: click, Ctrl+click, Shift+click). With nothing selected, the **focused** item is the one to copy (classic file manager rule). The ".." / parent is never copied.
- The status bar already has a "Передачі" / "Transfers" placeholder label (`main_window.cpp`): replace it with the real block (hidden when there are no tasks).

## Scope
1. **Core: `TransferQueue`** (Qt Core only), one per app (not per window, inventory "several windows" note).
   - A task: kind (copy / move), sources (paths), target folder, state (`Queued`, `Running`, `Paused`, `DecisionNeeded`, `Failed`, `Done`, `Cancelled`), totals (files, bytes; counted on the worker before the start, the row shows "counting…" until then), done files and bytes, speed (bytes/s, smoothed), time left (shown only after 3 s of running), current file, the list of failed files with reasons, the pending conflict.
   - Tasks run one at a time in order. `pause`, `resume`, `cancel`, `cancelAll`, `moveUp` (queued tasks), `retryFailed`, `clearFinished`; at most 20 finished tasks kept (oldest dropped).
   - Notifications to the UI at most 10 per second (coalesced), never one per file.
2. **Core: the copy engine** (worker thread; file system calls through a Platform interface, one Qt-based implementation is fine where Qt is enough, OS-specific only where needed).
   - Copy a file: write to `<name>.duo-<random>.tmp` in the target folder in blocks (for example 1 MB), check the size, then rename to the final name. Keep the modification time (and on Windows the read-only/hidden attributes) of the source.
   - Folders: create the folder and copy its content recursively. Symbolic links are copied as links where the OS allows, never followed into loops.
   - **Move within the same volume**: a rename of the top items (instant; no queue row needed for a single fast rename, but if it is part of a task it completes at once). **Move across volumes**: copy, check, then delete the source item by item (a source is deleted only after its copy is published).
   - Pause stops between blocks; cancel stops between blocks, removes the current `.tmp`, keeps what was published; the row says how much was done ("Скасовано: 37 з 120 файлів").
   - **Free space** check before the start (Platform `VolumeProvider` or `QStorageInfo`): not enough → state `Failed` with the message from the inventory and only "Скасувати" (remove) and "Retry".
   - Copying a folder into itself or into its own subfolder: refused with a clear row message, nothing copied.
   - One file's error (no access, file in use, disk error): recorded with its reason, the task goes on.
3. **Conflicts** (an item with the same name exists in the target):
   - The task stops at that item in `DecisionNeeded`; **the next queued tasks start meanwhile** (so "one at a time" means one *running* at a time).
   - Choices in the row: **Skip**, **Replace**, **Replace if newer**, **Keep both** (the new one gets " (2)", " (3)"… before the extension), **Other name…** (an inline text field in the row, the name checked for validity and for a new clash), and for a folder onto a folder **Merge** (its content goes on with its own conflicts). A check box **"For all in this task"** applies the same choice to the next conflicts of the same kind.
   - The row shows both items: size and date, with the **newer** and the **larger** one highlighted.
   - A file and a folder with the same name: only Skip, Keep both, Other name… (never replace one with the other).
   - Replace is safe: the new file is written to `.tmp` first; the old one is replaced only when the new one is complete.
4. **App: commands and keys**
   - F5 copy, F6 move: the selected items (or the focused one) of the **active** pane into the folder of the **other** pane. One pane mode or the same folder in both panes: no action, a status bar message for 3 s ("Відкрийте іншу папку в другій панелі" / "Open another folder in the other pane"). No question before the start.
   - Physical keys in the 013 table (F5, F6). F5 no longer refreshes; Ctrl+R and ↻ do (update the 015 key table and its test).
   - Both panes refresh by themselves (015 watcher) as files appear; the target pane selects the copied items when the task finishes if that folder is still shown.
5. **App: the "Передачі" block and list**
   - The block at the right of the window status bar, as in the inventory; hidden with no tasks; "+N" for more tasks; a different colour and the text "Потрібне рішення" when any task waits for a decision.
   - Click → a non-modal list (a popup panel above the status bar or a small tool window, your choice; it must not block the window) with one row per task as in the inventory, "Скасувати все" at the top, "Очистити" for finished ones, "Показати" on a finished task opens its target folder in the active pane, "Показати причини" lists the failed files with reasons.
   - Painted icons only (no font symbols: startup font scan).
6. **Exit during transfers**: one question "Передачі тривають" with "Дочекатися" / "Скасувати й вийти" (default: wait). On "Дочекатися" the window stays open and the transfers go on; the user closes it again later.
7. Translations for every new text (`duo_uk.ts`, 0 unfinished).

## Out of scope
Delete, rename, new folder (021); Ctrl+Z (022); clipboard, "Copy as…", the toast (023); drag and drop (C7); copy within one pane to another folder; archives; servers; progress on the taskbar icon; speed limit, hash check, saving the queue between runs.

## Acceptance criteria
1. Core tests (`tst_transfers`):
   - every task state and transition; pause, resume, cancel at any moment (before, during a big file, between files) with **no `.tmp` left** and published files kept;
   - copy and move of files and nested folders; same-volume move is a rename (sources gone, no data copy: check with a large file and the time); cross-volume move only deletes a source after its copy (simulate with a fake volume boundary in the Platform interface if CI has one volume);
   - every conflict choice, "For all in this task", folder Merge, file vs folder, Keep both numbering, Other name validation; nothing replaced without an answer; the next task runs while one waits;
   - an unreadable source file and a read-only target: collected as failures, the task goes on; "Retry failed";
   - not enough space (fake volume provider): the task does not start, message as in the inventory;
   - a folder into itself: refused;
   - modification times kept;
   - notifications coalesced (≤ 10 per second while copying 10,000 small files).
2. **Speed** (this PC, report the numbers):
   - copy one 4 GB file on the same disk: throughput within 15 % of the OS copy (`copy` / Explorer) on this PC;
   - copy 100,000 small files (1 KB): the UI never stalls more than 50 ms (list-probe style timer), the transfers list scrolls smoothly, the task finishes; give the time and compare with Explorer or `robocopy` on the same data;
   - resize-probe while a copy runs: 0 mismatched, frames as `main`;
   - startup-probe median as `main` ±10 ms (the queue is created lazily or cheaply).
3. Manual checks in the app with screenshots (Ukrainian UI, light and dark): the status bar block while copying; the list with two tasks (one running, one queued); a conflict row with the choices; a failed-files row; "Недостатньо місця".
4. CI green on Windows, Linux and macOS with test totals and no "not ok" line in any job log; read the GCC/Clang build logs. 0 warnings. The `_GLIBCXX_ASSERTIONS` Linux build stays.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
startup-probe --warm-only --runs 9    (alternate with main)
resize-probe --runs 1 --steps 10      (with a copy running)
```

## Manual checks for the author
1. Select a few files and a folder in the left pane, open another folder in the right pane, press **F5**: the files appear on the right; the "Передачі" block shows progress while it runs and disappears when done (finished tasks stay in the list).
2. Copy a big file and press "Пауза", then "Продовжити", then copy again and "Скасувати": no half file stays in the target.
3. Copy the same files again: the task waits with "Потрібне рішення"; try "Пропустити", "Замінити", "Зберегти обидва" and "Для всіх у цьому завданні".
4. **F6** moves: the files leave the left folder.
5. While a big copy runs, keep browsing folders and resizing the window: nothing freezes.
6. Close DUO during a copy: one question "Передачі тривають".

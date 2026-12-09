# 020-fix-3: problems the author found by hand

Status: done (PR #55, CI green on 3 OS at 7c65278)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

020-fix-2 is good: CI green on Windows, Linux and macOS (head f5bb9e1), `symbolicLinksCopiedAsLinks` runs everywhere without SKIP.

The author tried F5/F6 on Windows 11 (dark theme). He found three problems. All three were on drive C:, so the moves were same-volume moves (renames).

## Problem 1: "38 з 19 файлів"
The author moved a folder back to where an earlier copy of it already was (a folder-on-folder conflict, answered with Merge, then file conflicts inside). The row showed:
```
Переміщення · 19 файлів → C:\Users\AZ
38 з 19 файлів
```
"Done" went past the total. The count is probably added twice in the same-volume move path, for example:
- `renameItem` Merge adds `children.size() - 1` to the total;
- the "not a rename after all" fallback adds `countTree - 1`;
- a skipped or failed child is counted in more than one place.

Find the real cause.

Also, a same-volume move of **one folder** showed "Переміщення · 1 файл → …". A folder is not a file.

**Required:**
1. Done never exceeds the total, in every path. This includes copy and move, same-volume and cross-volume, Merge, Skip, Replace, Keep both, failures, the rename fallback and Retry failed. Add a check in the queue (debug assert or test helper) that `doneFiles <= totalFiles` at every notification. Run it in the conflict, merge and failure tests.
2. Add a test that repeats the author's case: copy a folder of 50 files to B, then move it back from B over the original A on the same volume. Answer Merge, then Replace for all. At the end the counts are exact, and the source folder in B is gone.
3. The title and the row text never call a folder a file. When the total is a count of top-level objects (a same-volume move), say objects. For example: "1 папка", "3 об'єкти", "з 3 об'єктів". Use plural forms in `duo_uk.ts`.

## Problem 2: a decision for every file inside the merged folder, and no "For all" in sight
After Merge, the author had to answer the conflict of each of the ~50 files inside one by one.

The "Для всіх у цьому завданні" check box exists in the code (`transfers_panel.cpp:245`), but it was **not visible** on his screen. The conflict row is clipped at the bottom of the panel: the row of choice buttons is the last thing visible (screenshot, window 785×597 and also wide).

**Required:**
1. The whole conflict row is always visible: the two objects, all the choice buttons, "Для всіх у цьому завданні" and the "Інше ім'я…" field. This must hold at the smallest window size and with two or more tasks in the list. The panel grows to fit, or it scrolls, but the conflict row is never cut. Add a screenshot of the conflict at the minimum window size, light and dark.
2. Put the check box on the same line as the buttons, before them, so it is seen before a choice is made.
3. Default stays **unchecked**: nothing is replaced in bulk without the user asking.

## Problem 3: "Не вдалося замінити наявний файл (Access is denied.)"
The author copied a folder, then copied or moved it again onto the copy and chose Replace. One file failed on Windows, every time, with Retry too:
```
C:\Users\AZ\01\{66A7A65F-1221-4F8E-8D91-923763275635}.source — Не вдалося замінити наявний файл (Access is denied.)
```
This is most likely a file with the **read-only** attribute. Task 020 keeps attributes, so the copy is read-only too. `MoveFileEx(..., MOVEFILE_REPLACE_EXISTING)` refuses to replace a read-only file. The author then has no way to finish: Retry fails the same way.

Check that this is the cause (make a read-only file, copy it twice, choose Replace).

**Required (manager's decision; the author can still change it):** when the user chose Replace, or Replace if newer and the incoming file is newer, the existing read-only file is replaced. DUO clears the read-only attribute of the **existing target file** just before the replace. If the replace still fails, DUO puts the attribute back and records the failure with the system text. No extra question: the user already said "Replace".
- This is done inside the Platform layer (Windows only; on Linux and macOS a read-only file in a writable folder is already replaced by `rename`).
- The test `readOnlyTargetCollected` changes: a read-only target file **is** replaced after Replace. On Windows, the new file keeps the **source's** attributes. A folder that cannot be written (Unix) is still a collected failure.
- A file locked by another program (Windows sharing violation) is still a collected failure. If you can make one in a test, test it; if not, say so in the report.

## Problem 4: the reasons take an extra click
When the block says "Передачі: щось не вдалося", the author clicks it, and then has to click "Показати причини" as well. Anyone who opens the list after a failure wants to see the reason.

**Required:**
1. The reasons of a task with failed files are **shown open by default**. The button toggles them, and reads "Сховати причини" while they are open. The box keeps a limited height and scrolls when there are many reasons.
2. A click on the block while it says "щось не вдалося" opens the list scrolled to the first task with a problem. That is a task that did not start, or one with failed files.
3. Add a screenshot of this state.

## Also
- Read the job logs of every CI run for "not ok", "warning:" **and "# SKIP"**. Every skip must have a reason that is true on that system.

## Acceptance criteria
1. Problems 1, 2, 3 and 4 are fixed as described, each with a test (problem 2 with screenshots).
2. CI green on Windows, Linux and macOS: 0 "not ok", 0 warnings, and no new SKIP.
3. A section "020-fix-3" in `reports/020.md`: the causes found, what changed, the new screenshots.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks on all three systems, reading each job log.

## Manual checks for the author (after this fix)
1. Copy a folder with many files to the other pane (F5). Then move it back over the original (F6), choose "Об'єднати", tick "Для всіх у цьому завданні", choose "Замінити". Expected: one decision for the folder and one for the files. The counter never goes past the total, and nothing is left behind.
2. Make a file read-only (Properties → Read-only), copy it to the other pane twice, choose "Замінити" the second time. Expected: it is replaced, no "Access is denied".
3. Cause a failed file, then click "Передачі: щось не вдалося" in the status bar. Expected: the reason is visible at once.
4. Make the window as small as it goes and cause a conflict. Expected: all buttons and the check box are visible.

# 020-fix-12: say why nothing changed

Status: open
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem (author, by hand)
Copy or move an empty folder a second time (the folder is already in the target).
The result line says "Нічого не змінено". The author knows why (it is a repeat), an ordinary
user does not. **Rule from the author: every time the program does not do what the user asked,
the line says why.**

Cause: a folder that already exists in the target is merged, and a merge counts nothing
(`transfer_worker.cpp`: only new folders bump `copiedFolders`, and `alreadyThere` counts files only).
So nothing explains the folder, and `TransferTexts::result()` falls back to "Nothing changed".

## What the line must say
1. "Already there" gets nouns, like fix-11: "5 файлів уже були", "1 папка вже була", "3 папки вже були",
   "5 файлів і 1 папка вже були".
2. A folder that already existed in the target counts as "already there" **only if nothing new went
   into it** (no file or folder copied, moved, saved as "(2)" inside it, at any depth). A folder that
   received something is not mentioned: its new files already explain it.
   Examples:
   - an empty folder copied again: "1 папка вже була";
   - a folder with 5 files copied again, all the same: "5 файлів уже були" (the folder is not
     mentioned: the files say it);
     only if the whole tree has no files at all (only empty folders): "3 папки вже були";
   - a move again on the same disk where the folder exists and is empty: the source folder is removed
     (as decided 2026-12-09 for the same file) and the line says "1 папка вже була".
3. "Nothing changed" is removed. Every object the user chose must be explained by at least one part
   of the line (copied / moved / already there / saved as "(2)" / kept existing / left in source /
   same object / failed). If the parts are still empty, that is a bug: `Q_ASSERT` in debug builds,
   and a test that walks every case.

## Scope
1. Core: count "already there" folders by the rule in point 2 (for example `alreadyThereFolders`).
2. `TransferTexts::result()`: new wording with `%n` plurals; `duo_uk.ts` with all plural forms
   (1 файл / 2 файли / 5 файлів уже були; 1 папка вже була / 2 папки / 5 папок уже були).
3. `docs/design/transfer-conflicts.md` section 7 is updated by the manager; do not touch it.
4. Nothing else changes.

## Acceptance criteria
1. Core tests: empty folder copied twice -> 1 folder already there, 0 copied; tree of only empty
   folders (3) copied twice -> 3 already there; folder with 5 same files copied twice -> 5 files already
   there, 0 folders; existing folder that gets 1 new file -> 1 file copied, 0 folders already there;
   the same for a move on one disk and across disks.
2. Text test: the example lines above in English and Ukrainian; no case gives an empty line or
   "Nothing changed" (the string is gone from both `.ts` files).
3. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
4. Section "020-fix-12" in `reports/020.md`.

## Manual check for the author
1. Copy an empty folder to the other pane twice: the second time the line says "1 папка вже була".
2. Copy a folder with files twice: the second time "N файлів уже були".

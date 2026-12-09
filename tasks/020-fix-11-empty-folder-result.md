# 020-fix-11: result line says "Moved 0" for an empty folder

Status: done
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem (author, by hand)
Copy or move an empty folder. The result line says "Переміщено 0" / "Скопійовано 0".
The folder was copied or moved, so "0" reads as "nothing happened".

Cause: `TransferTexts::result()` (`src/app/transfer_texts.cpp`) shows only `copiedFiles`,
and when every part is 0 it falls back to `Copied %1`.arg(0). Folders are never counted.

## What the line must say
The result line names what was done, with the noun and Ukrainian plural forms (`%n`):
- only files: "Скопійовано 12 файлів" / "Переміщено 1 файл"
- only folders: "Скопійовано 1 папку" / "Переміщено 3 папки"
- both: "Скопійовано 12 файлів і 2 папки"
- the other parts stay as they are: "· 300 вже були", "· 3 збережено як «(2)»", ...

What counts as a folder:
- a copy, or a move between disks: a folder that did **not** exist in the target and was created there
  (a folder merged into an existing one is not counted; its files are);
- a move on one disk that renames a whole folder: that folder counts as 1 folder (its files are not
  counted, as today).

Never show "0": if nothing at all was copied or moved and no other part applies (for example every
object failed), the line shows only the failure text that exists today. If the line would be empty,
show "Нічого не змінено" ("Nothing changed").

## Scope
1. Count new folders in the worker (`TransferTaskInfo`, for example `copiedFolders`), on both paths
   (copy loop and rename).
2. Change `TransferTexts::result()` and the English source strings with `%n` plurals; update `duo_uk.ts`
   with all Ukrainian plural forms (1 файл / 2 файли / 5 файлів; 1 папку / 2 папки / 5 папок).
3. Update `docs/design/transfer-conflicts.md` section 7 examples to the new wording.
4. Nothing else changes.

## Acceptance criteria
1. Tests (Core): copy an empty folder -> 0 files, 1 folder; move an empty folder on one disk -> 1 folder;
   copy a tree of 3 folders and 5 files into an empty target -> 5 files, 3 folders; copy into a target
   where the folder exists -> 0 new folders, files counted.
2. Test (texts): the four example lines above, in English; no line contains " 0".
3. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
4. Section "020-fix-11" in `reports/020.md`.

## Manual check for the author
1. Copy an empty folder (F5): the line says "Скопійовано 1 папку".
2. Move a folder with files to another disk (F6): "Переміщено N файлів і 1 папку".

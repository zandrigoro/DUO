# 020-fix-12: the result line explains every object

Status: open
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem (author, by hand)
Copy or move an empty folder a second time (it is already in the target). The line says
"Нічого не змінено". The author knows why (a repeat); an ordinary user does not.
**Rule from the author: every time the program does not do what the user asked, the line says why.**
He asked to think through all cases, so he does not have to come back to this.

Causes found by the manager:
- a folder that already exists is merged, and a merge counts nothing (only new folders bump
  `copiedFolders`; `alreadyThere` counts files only);
- `Self` (source and target are one place) counts files: an empty folder gives 0 (`selfCounts`);
- "Новіші з двох" puts the files it keeps into `keptExisting`, whose text says "you kept the existing ones";
- a file meeting a folder of the same name is "(2)" with no reason given;
- "Cancelled: 0 of 67" shows a 0;
- a pipe, socket or device file (Linux, macOS) goes to `copyFile`: opening a pipe can block forever.

## What to build
The full design is `docs/design/transfer-conflicts.md` section 7 (7.1-7.4). Implement every row.
Author's second rule (2026-12-09): **one pattern, no mixture**. The line has at most two parts,
always in this order: "Скопійовано N …[: details]" and "Не скопійовано N …: reasons"
(a move: "Переміщено" / "Не переміщено"). Even a task that did not start begins with "Не скопійовано:".
In short:
1. Every part names what it counts (файл/папку, plurals with `%n`), and no part is ever "0".
   Replace the old separate parts ("N вже були", "N збережено як «(2)»", "N not copied: you kept…",
   "N left in the source…", "N — the same file(s)…", "Failed: N", "Cancelled: N of M") with the
   two-part pattern. Reasons in part 2 come in the fixed order of table 7.3.
2. New counters where a row has none: folders already there (row 7: only if nothing new went into it,
   at any depth), same place counted as objects (row 8, files and folders apart), replaced (row 2),
   kept because the existing is newer (row 10, apart from row 9), name taken by the other type
   (row 4, apart from "Обидві", row 3), not a regular file (row 11), not done because cancelled (row 12).
3. Row 11: detect it before opening (`QFileInfo` is not enough on Unix; use the Platform layer,
   `lstat` `S_ISREG`/`S_ISDIR`/`S_ISLNK`), count it while counting, never open it.
4. Row 12 (cancel): "Скопійовано 6 файлів · Не скопійовано 61 файл: ви скасували"; with nothing done
   "Не скопійовано 67 файлів: ви скасували".
5. "Nothing changed" is removed from the code and both `.ts` files. If no part applies:
   `Q_ASSERT` in debug builds.
6. `duo_uk.ts`: all Ukrainian plural forms (1 файл / 2 файли / 5 файлів; 1 папку / 2 папки / 5 папок).
   With a single reason it agrees with the count: "Не скопійовано 1 папку: уже була" /
   "Не скопійовано 5 файлів: уже були".
7. The design document is the manager's; do not edit it. If a row cannot be done as written, say so
   in the report ("Blocked"), do not change the wording silently.

## Acceptance criteria
1. Core tests, one per row of 7.2 and 7.3, each for copy, move on one disk and move across disks where it
   applies. Among them: an empty folder copied twice -> 1 folder already there; a tree of only empty
   folders (3) twice -> 3 folders already there; a folder with 5 same files twice -> 5 files already
   there, 0 folders; an existing folder that gets 1 new file -> 1 file copied, no folder mentioned;
   F5 into the same folder with an empty folder -> 1 folder on this place.
2. Row 11 on Linux and macOS: a FIFO in the source is skipped, counted, and the task does not hang
   (test with a time limit).
3. An invariant test: for every row and mixes of rows, the parts explain every chosen object
   (the sum of the counters equals what was counted).
4. Text tests: every example line of 7.1 and 7.4 in English and Ukrainian; every line starts with
   "Скопійовано", "Переміщено", "Не скопійовано" or "Не переміщено" (English: Copied / Moved / Not copied /
   Not moved); no line contains " 0"; no line is empty.
5. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
6. Section "020-fix-12" in `reports/020.md`, with a screenshot of rows 3, 5, 6 and 12.

## Manual check for the author
1. Copy an empty folder to the other pane twice: the second time "Не скопійовано 1 папку: уже була".
2. Copy a folder with files twice: "Не скопійовано N файлів: уже були".
3. Copy a folder when both panes show the same folder: "Не скопійовано 1 папку: уже на цьому місці".

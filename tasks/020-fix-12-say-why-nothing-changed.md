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
The full table is `docs/design/transfer-conflicts.md` section 7 (7.1 and 7.2). Implement every row.
In short:
1. Every part names what it counts (файл/папку, plurals with `%n`), and no part is ever "0".
2. New counters where a row has none: folders already there (row 5: only if nothing new went into it,
   at any depth), same place counted as objects (row 6, files and folders apart), replaced (row 2),
   kept because the existing is newer (rows 9-10, apart from rows 7-8), name taken by the other type
   (row 12, apart from "Обидві"), not a regular file (row 13).
3. Row 13: detect it before opening (`QFileInfo` is not enough on Unix; use the Platform layer,
   `lstat` `S_ISREG`/`S_ISDIR`/`S_ISLNK`), count it while counting, never open it.
4. Row 15: "Скасовано: скопійовано 6 з 67 файлів"; with nothing done "Скасовано: нічого не скопійовано".
5. "Nothing changed" is removed from the code and both `.ts` files. If no part applies:
   `Q_ASSERT` in debug builds.
6. `duo_uk.ts`: all Ukrainian plural forms (1 файл / 2 файли / 5 файлів; 1 папка вже була /
   2 папки вже були / 5 папок уже були; 1 папку / 2 папки / 5 папок).
7. The design document is the manager's; do not edit it. If a row cannot be done as written, say so
   in the report ("Blocked"), do not change the wording silently.

## Acceptance criteria
1. Core tests, one per row of 7.2, each for copy, move on one disk and move across disks where it
   applies. Among them: an empty folder copied twice -> 1 folder already there; a tree of only empty
   folders (3) twice -> 3 folders already there; a folder with 5 same files twice -> 5 files already
   there, 0 folders; an existing folder that gets 1 new file -> 1 file copied, no folder mentioned;
   F5 into the same folder with an empty folder -> 1 folder on this place.
2. Row 13 on Linux and macOS: a FIFO in the source is skipped, counted, and the task does not hang
   (test with a time limit).
3. An invariant test: for every row and mixes of rows, the parts explain every chosen object
   (the sum of the counters equals what was counted).
4. Text tests: every example line of section 7 in English and Ukrainian; no line contains " 0";
   no line is empty.
5. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
6. Section "020-fix-12" in `reports/020.md`, with a screenshot of rows 3, 5, 6 and 12.

## Manual check for the author
1. Copy an empty folder to the other pane twice: the second time "1 папка вже була".
2. Copy a folder with files twice: "N файлів уже були".
3. Copy a folder when both panes show the same folder: "1 папка вже на цьому місці".

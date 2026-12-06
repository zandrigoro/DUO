# 009-fix-1: Name without extension and an "Ext" column, live tile reflow

Status: done (PR #18)
Roadmap item: C3 (Qt), fix for task 009 (pull request #18, not merged yet)
Work on the **existing** branch `task/009-icon-view` and push to pull request #18. First merge `origin/main` into it. Add a section "Fix 1" to `reports/009.md`.

## Why
The author's manual check of 008/009: the extension is shown twice (in the name and in Type), and Type is in capitals ("TXT"). Author's decision of 2026-12-06 (`docs/DECISIONS.md`): **as in Total Commander**. Also the report of 009 asks about tiles that reflow only after a resize stops.

## Scope
1. **Table columns become: Name, Ext, Size, Modified** (the Type column is removed).
   - Name: for files, the name **without** the last extension ("report" for `report.txt`, "archive.tar" for `archive.tar.gz`). For folders the full name (a dot in a folder name is not an extension).
   - Ext: the last extension **as it is written in the file name** (no case change, no dot): `txt`, `JPG`, `gz`. Empty for folders and for files without an extension.
   - A name that starts with a dot and has no other dot (`.gitignore`, `.env`) has **no** extension: Name shows `.gitignore`, Ext is empty. A name ending with a dot (`file.`) has no extension either.
   - Sorting by Ext: locale-aware and natural like names, ties by name; empty values last (as in 008). Sorting by Name uses the shown name (without extension), ties by extension.
   - Column header texts through `tr()`: "Name", "Ext", "Size", "Modified" (Ukrainian "Ім'я", "Розш.", "Розмір", "Змінено"); the Ext column is narrow by default (fits about 5 characters).
   - `ColumnState` / `SortState` ids: replace `type` by `ext`.
   - Icon view tiles keep the **full** name with the extension (a tile has no Ext column).
   - Tests in Core: the split rules above (including `.gitignore`, `file.`, `a.b.c`, folders with dots, Ukrainian names, composed/decomposed), sort by Ext both directions, sort by Name ties by Ext.
2. **Live tile reflow**: try reflowing the icon view during the drag (for example a 0 ms layout delay, or a cheaper own reflow). Measure with `resize-probe --steps 10` on the 101,000-object folder in icon view **and** on a normal folder (about 200 objects). Keep live reflow only if both give 0 mismatched and no resize frame over 16 ms in the probe; otherwise keep Qt's current delay and put the numbers in the report.
3. Keep the speed of 008/009: re-run list-probe (table and icons) and give the numbers.

## Acceptance criteria
1. CI green on Windows, macOS, Linux; 0 warnings; test totals in the log.
2. Table shows Name without extension and the Ext column as written in the name; tiles show the full name (screenshots, Ukrainian UI, with `.txt`, `.JPG`, `.tar.gz`, `.gitignore`, a file without extension and a folder with a dot).
3. Tests from Scope 1 pass.
4. list-probe within the 008/009 limits (table and icons).
5. Live reflow decision with the resize-probe numbers from Scope 2.
6. `duo_uk.ts` has no unfinished entries.

## Manual checks for the author
1. The table has columns Ім'я, Розш., Розмір, Змінено. Names have no extension; the extension is in "Розш." in small letters as in the file name.
2. Sort by "Розш.": files of the same extension are together.
3. In icon view the tiles show the full name with the extension.
4. In icon view, drag the window edge slowly: tiles rearrange during the drag (if live reflow was kept; the report says).

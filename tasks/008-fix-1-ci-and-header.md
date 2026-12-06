# 008-fix-1: CI on macOS and Linux, sort arrow, size format

Status: todo
Roadmap item: C3 (Qt), fix for task 008 (pull request #15, not merged yet)
Work on the **existing** branch `task/008-file-list-table` and push to pull request #15. First merge `origin/main` into it. Add a section "Fix 1" to `reports/008.md`.

## Why
Review of PR #15: Windows numbers are very good, but CI is red on macOS and Linux, and the report asks two questions. The manager's answers are below (the size format is the author's choice; if the author picks the other option, the manager will update this file before you start).

## Scope
1. **macOS build** fails: `file_list_model.h:84`: `FileListModel::sort` hides the overloaded virtual `QAbstractItemModel::sort(int, Qt::SortOrder)` (`-Werror,-Woverloaded-virtual`). Fix it properly (rename the Core method, or `using`, or implement the virtual one), not by turning the warning off.
2. **Linux test fails**: `tst_file_list sortOf100000RowsIsFast`: with 101,000 rows `file10.txt` comes before `file2.txt`. The small natural-order test passes, so the large path (sort keys, `QCollatorSortKey`, parallel preparation) does not keep the natural number order on Linux (and maybe macOS). Find the root cause (for example: `QCollatorSortKey` ignores numeric mode on this backend, or the per-thread collators get different settings) and fix it so **the large path gives exactly the same order as the small path on every OS**. Add a test that compares the order of both paths on the same mixed list (numbers, Ukrainian, case, composed/decomposed). The speed limits of task 008 still hold; re-run list-probe on Windows and give the numbers.
3. **Sort arrow**: Qt 6.12's `windows11` style draws no sort indicator in the header. Draw a small arrow ourselves in the header of the sorted column (up = ascending, down = descending), using palette colours so it works in Light and Dark, on all three OS. Keep it simple (a header subclass or a proxy style for the header only). Screenshot in Light and Dark.
4. **Size format**: show sizes as compact units from the system locale (`QLocale::formattedDataSize`, for example "121 KB", "4.5 MB" in English and the Ukrainian form in Ukrainian UI), and the exact byte count with digit grouping in the cell's tooltip. Sorting stays by the exact byte count. Update the tests.
5. Wait until CI is **green on all three OS** before writing "done" in the report.

## Acceptance criteria
1. CI green on Windows, macOS, Linux; 0 warnings; test totals in the log.
2. New test: large and small sort paths give the same order (passes on all three OS).
3. list-probe on Windows still within the 008 limits (numbers in the report).
4. Sort arrow visible in Light and Dark (screenshots); size column in compact units with exact bytes in the tooltip (screenshot).
5. `duo_uk.ts` has no unfinished entries.

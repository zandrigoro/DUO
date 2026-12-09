# 020-fix-8: one conflict design, and a red build

Status: done (PR #55; Windows and Linux green at 0d49548, macOS build in fix-10)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem 1: CI is red (head aff65e0)
- **Linux and macOS do not build.** GCC and Clang stop with `-Wmissing-field-initializers` on `ConflictAnswer{...}` in `tests/tst_transfers.cpp`, lines 531, 834, 835, 847, 864, 877, 891–894 and 911: the new field `sameFiles` is missing. This is the **same lesson as 017-fix-1**: MSVC does not catch this warning. Fix every brace init of a struct that got a field. Do not suppress the warning.
- **Windows: `tst_refresh` failed** `aBurstOfHintsGivesAtMostTwoReads` (`tst_refresh.cpp:433`, 3 reads where at most 2 are allowed). That test is not about transfers.
  - Find whether this branch can affect it (for example, the panes now read a folder again when a transfer finishes), or whether it is timing on a slow runner.
  - Report what you found.
  - Do not loosen the check until it tests nothing. If it needs more room, say how much and why.

**Before writing the report**, read every CI job log for "error:", "warning:", "not ok" and "# SKIP" (docs/MANAGER.md asks the manager to; do it yourself first).

## Problem 2: conflicts, designed once
The author tried fix-7 and found the folder card confusing. The card has a drop-down **and** buttons, and it is not clear which one acts. "Зберегти обидва" and "Зберегти обидві" do different things. And it is not clear why one button is highlighted.

The manager wrote one design for all conflicts: **`docs/design/transfer-conflicts.md`**. It replaces every conflict card of 020 and fixes 3–7. Implement it exactly:
- Classify each object during counting (section 1).
- Non-conflicting objects go at once (section 2).
- **At most one question per task**, with outcome buttons: Нові / Наявні / Новіші з двох / Обидві / Вирішити для кожного… (section 3). With a single file: Новий / Наявний / Обидва.
- The list "Вирішити для кожного…": two check boxes per row (section 4).
- Moves (section 5), non-conflicts (section 6) and the result line (section 7).
- **No highlighted button anywhere on the card.** Enter does nothing there; Escape is "Скасувати завдання".
- Remove what the design drops:
  - the folder card and the "Однакові файли" drop-down;
  - "Для всіх у цьому завданні";
  - "Інше ім'я…" on conflicts (renaming will be its own command, task 021);
  - the per-file card flow, except for "Вирішити для кожного…".

  Remove their code, strings and tests. Rewrite the tests to the new rules; do not leave old ones skipped.

## Acceptance criteria
1. CI green on Windows, Linux and macOS: 0 "error", 0 warnings, 0 "not ok", no new SKIP. `tst_refresh` is explained in the report.
2. Every row of the tables in sections 1, 5, 6 and 7 of the design has a Core test. Every button and the list in sections 3 and 4 have a probe check (PASS lines). Screenshots, light and dark, 780×560 and wide:
   - `18-one-question` (140 different files);
   - `19-one-file`;
   - `20-decide-each`;
   - `21-result-line`.
   Old conflict screenshots that no longer exist are deleted.
3. Speed: the classification adds at most 10 % to the counting time of the 100,000-file case (measure both).
4. Strings in `duo_uk.ts`; 0 unfinished; unused entries removed.
5. A section "020-fix-8" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the probes and the PR checks, reading each job log.

## Manual checks for the author (after this fix)
1. Copy a folder twice, without changing anything. Expected: no question at all; the result says "… вже були".
2. Change two files in the source and copy again. Expected: one question, "2 файли … Які версії залишити?". "Нові" replaces them.
3. Move a folder back onto its copy. Expected: the source is gone, or the result says what stayed and why.

## Author's decision
(pending)

# 020-fix-8: a clear folder card, and a red build

Status: open
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem 1: CI is red (head aff65e0)
- **Linux and macOS do not build.** GCC and Clang stop with `-Wmissing-field-initializers` on `ConflictAnswer{...}` in `tests/tst_transfers.cpp`, lines 531, 834, 835, 847, 864, 877, 891–894 and 911: the new field `sameFiles` is missing. This is the **same lesson as 017-fix-1**: MSVC does not catch this warning. Fix every brace init of a struct that got a field. Do not suppress the warning.
- **Windows: `tst_refresh` failed** `aBurstOfHintsGivesAtMostTwoReads` (`tst_refresh.cpp:433`, 3 reads where at most 2 are allowed). That test is not about transfers.
  - Find whether this branch can affect it (for example, the panes now read a folder again when a transfer finishes), or whether it is timing on a slow runner.
  - Report what you found.
  - Do not loosen the check until it tests nothing. If it needs more room, say how much and why.

**Before writing the report**, read every CI job log for "error:", "warning:", "not ok" and "# SKIP" (docs/MANAGER.md asks the manager to; do it yourself first).

## Problem 2: the folder card is confusing
The author tried fix-7 (screenshot: folder "05", 440 same-name files). His words: "я розробник і не розумію, що мені робити: чи вибирати зі списку, чи тиснути кнопку". Two reasons:
- The card has a drop-down **and** a row of buttons, and it is not clear which one acts.
- "Зберегти обидва" is in the drop-down (for files), and "Зберегти обидві" is a button (for the folder). Two near-identical words do different things.

**Required: no drop-down. The buttons themselves are the answer, one click.**
```
Папка «05» вже є в цільовій папці · однакових файлів усередині: 440
Нова:    папка   08.12.2026 21:50
Наявна:  папка   26.11.2026 14:30
Об'єднати папки, а однакові файли:
[Залишити новіші]  [Замінити всі]  [Пропустити всі]  [Зберегти обидва]  [Питати про кожен]
[ ] Для всіх у цьому завданні
Або з усією папкою:  Зберегти обидві поруч · Інше ім'я… · Не копіювати цю папку
```
- **The first row:** each button means "merge the folders, with this rule for same-name files". "Залишити новіші" is the primary (default) button. One click answers the whole folder.
- **Count 0:** the first row is replaced by one primary button, "Об'єднати".
- **While counting:** the count shows "рахую…". The buttons work at once.
- **The last line:** small flat link-style buttons for the whole folder, so they do not compete with the first row. "Зберегти обидві поруч" creates "05 (2)". "Не копіювати цю папку" (or "Не переміщувати…" for a move) skips the folder.
- **Keyboard:** Enter is the primary, and Escape is "Не копіювати цю папку". Only while the card has focus, as before.
- Remove the drop-down and its strings.
- The file card (a single file conflict) is unchanged.

## Problem 3: a move with files that are already there
fix-7 reported: on a move with Merge and "Залишити новіші", a same-name file that is not newer is skipped. So it stays in the source, and so does its folder. In the author's case, 67 files stayed and nothing was reported.

**Decision:** see the section "Author's decision" at the end; the manager adds it there before you start. If it is not there, do the recommended option:
- on a **move**, a same-name file whose size and modification time are equal to the existing one is treated as already moved. The existing file stays, the source file is removed, and it counts as moved;
- a file that is really older (or different in size with the same time) is still skipped, and stays in the source.

In either case, the result must tell the user what stayed behind. For example: "Переміщено: 60, залишилось у джерелі: 7 (наявні новіші)". The status-bar result and the finished row both show it.

## Acceptance criteria
1. CI green on Windows, Linux and macOS: 0 "error", 0 warnings, 0 "not ok", no new SKIP. `tst_refresh` is explained in the report.
2. The folder card as described, with a probe check per button (PASS lines). Screenshots, light and dark, 780×560 and wide: `14-folder-card` again, and `17-folder-card-no-same-files` (count 0).
3. Problem 3 with tests: identical files on a move, older files on a move, and the result text.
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
1. Copy a folder twice. Expected: one card and one click on "Залишити новіші", with no list to open.
2. Move a folder back onto its copy. Expected: the source is empty and gone, or the result says what stayed and why.

## Author's decision
(pending)

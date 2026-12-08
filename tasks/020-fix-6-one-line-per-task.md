# 020-fix-6: one line per task

Status: done (PR #55, CI green on 3 OS at 43f1021)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Why
020-fix-4 and 020-fix-5 are good: CI is green on Windows, Linux and macOS (head c51b0f9). The `.lnk` tests skip only on Linux and macOS, with a true reason.

The author tried fix-5 by hand at 785×597. The panel is calmer, but it still spends lines on little:
```
Передачі                                                    ×
Переміщення · 67 об'єктів → C:\Users\AZ
[====                    ]
6 з 67 об'єктів
[Скасувати]
  (decision card)
```
His proposals (2026-12-08), which the manager accepts:
1. Drop the "Передачі" title line.
2. Put the progress into the task's line.
3. Put "Скасувати" on the same line.
4. Show where the objects come **from**, not only where they go.
5. Align "Нове" and "Наявне" in the decision card so that sizes and dates are easy to compare.

## Scope

### 1. No title line
- The panel has no header row. To hide it, the user can:
  - click a small painted **⌄** at the right edge of the panel, on the first task's line (tooltip "Сховати панель"). It is a chevron, not ×, so it cannot be read as "cancel this task";
  - click the status-bar block again (as now);
  - press Escape while the focus is in the panel.
- "Скасувати все" (only while two or more tasks are active) sits just left of the ⌄, on the same first line.

### 2. One line per task
- The task line reads, for example:
  ```
  Переміщення · 6 з 67 об'єктів · Telegram Desktop → AZ        [Пауза] [Скасувати]
  ```
  - **From → to**: the source folder and the target folder, by their **last folder names**. A drive root shows as "C:\" (or "/" on Linux and macOS). The full paths of both are in the tooltip of the line. When the two last names are the same (for example `A\Photos → B\Photos`), show one more parent folder on each side until they differ ("A\Photos → B\Photos").
  - While counting: "Копіювання · рахую… → …".
  - When finished: "Скопійовано 21 з 22 файлів → …".
- The task's own buttons (Пауза/Продовжити, Скасувати, Вгору, Повторити, Прибрати, Показати) follow the text on the same line, inside the same limited row width as in fix-5. They are not at the window's far edge.
- Under the line, the thin bar. To its right, in small grey text, what only a long copy needs: "2,6 МБ з 3,5 МБ · 4,8 МБ/с · ще 1 хв". Leave out the parts that do not apply, for example bytes on a same-volume move.
- The current file is no longer a separate line. It is the tooltip of the task line.
- Failed files ("Не вдалося: 2 файли", the reasons, "Повторити невдалі") and the decision card stay below, as now.
- **Decision card, "Нове" and "Наявне"**: a small grid. The columns are the label, the size **right-aligned**, and the date with time, so equal parts sit under each other:
  ```
  Нове:     113 Б   26.11.2026 19:42
  Наявне:  1,2 МБ   26.11.2026 19:40
  ```
  - Use tabular (equal-width) digits if the UI font has them (`QFont::setFeature("tnum")` or the font's own), else the grid alignment alone.
  - The larger and the newer stay in bold.
  - A folder shows "папка" in the size column.
- When the window is too narrow for the text and the buttons, the path is shortened in the middle (as in the address bar). The buttons never wrap or hide.

### 3. Same rules as before
Auto-open on a decision, auto-close, the result in the status-bar block, the primary choice first, and the check box unchecked by default: all unchanged.

### 4. Also: the address tooltip always (author, 2026-12-08)
Task 019 showed the full-path tooltip on the address field only when some segments were hidden behind «. The author wants it **always**, also when the whole path is visible: the breadcrumb shows "C: › Users › AZ", and the tooltip gives the real path "C:\Users\AZ". Edit mode (Ctrl+L) still shows no tooltip. Update the 019 test or probe check: the tooltip is set in both cases.

### 5. Also: "Замінити, якщо новіший" becomes "Залишити новіший" (author, 2026-12-08)
The author could not tell what "Замінити, якщо новіший" does. The action stays the same:
- the incoming file replaces the existing one only when it is newer;
- otherwise, including equal times, the existing one stays.

Only the wording changes:
- Button: **"Залишити новіший"** (English source: "Keep the newer").
- Tooltip: "Замінити, лише якщо новий файл новіший за наявний; інакше залишити наявний".
- Update the report texts, the screenshots that show it, and any test that checks the label.

## Acceptance criteria
1. In the author's case (a move of 67 objects waiting for a decision, 785×597), the panel uses **at least 3 lines fewer** than in fix-5. The probe log prints the panel height before and after, and checks that the decision row is in view.
2. Screenshots in `docs/screenshots/020/`, light and dark, at 780×560 and about 1900 px wide: `8-decision-opened` again, plus `11-one-line-running` (two tasks running, one paused, "Скасувати все" visible) and `12-narrow-path-shortened`.
3. New and changed strings in `duo_uk.ts` with plural forms; 0 unfinished.
4. resize-probe: no worse than in fix-5.
5. CI green on Windows, Linux and macOS: 0 "not ok", 0 warnings, no new SKIP.
6. A section "020-fix-6" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the probes and the PR checks, reading each job log.

## Manual checks for the author (after this fix)
1. Move a folder back over its copy (F6). Expected: one line "Переміщення · N з M об'єктів · <звідки> → <куди> [Скасувати]", the bar, then the question with sizes and dates under each other, and no "Передачі" line.
2. Hide the panel with ⌄, then with Escape. Expected: both work.

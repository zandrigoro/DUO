# 030: One line style for actions in the status bar and the panel; submenu arrows

Status: done (PR #98, accepted 2026-12-10)
Roadmap item: C6 polish (author's feedback after 028).
Depends on: 029 (do it after 029 is accepted; it touches the same lines).
Branch: `task/030-status-line-inline`, new pull request.

## Goal
The status bar and the transfer panel write an action the same way before and after it is done: the verb, a space,
then what it is about. No column gap after the verb.

## Context (author, 2026-12-10, with screenshots)
"Коли в нас якась дія - Копіювання, Переміщення, Скасування - то кількість папок і файлів на відступі, а коли вже
відбулася - через пробіл. Пропоную уніфікувати - і об'єкти з якими проводиться дія писати через пробіл після Дії.
В самій панелі Копіювання - те саме - зробити без відступів, просто через пробіл. Таким чином ми також і дамо трохи
додаткового місця для довжини об'єктів, з якими відбувається дія."

Today:
- running task in the status bar: `Копіювання` | (column gap) `з «DUO-test» у «1-Фотограф» · 176 папок, 554 фай…`;
- the same row in the panel, also for a card: `Копіювання` | (gap) `з «Звідки (9)» у «Куди» · 5 файлів`;
- a finished one: `Скасовано: скопіювати 554 файли і 20 папок · Повторити дію` (one run of text).

## Scope
1. Running task rows (status bar and panel): the verb (bold as now) and the text after it are one run, separated by
   one space: **Копіювання** з «DUO-test» у «1-Фотограф» · 176 папок, 554 файли. The text uses the width freed by
   the gap; it is elided at the end (…) only when it does not fit.
2. The right part stays as it is and stays aligned: bytes, percent, [Скасувати] and the thin bar.
3. Same for every verb (Копіювання, Переміщення, Видалення, Скасування, Відновлення, …) and every place that drew
   the verb in its own column (024 "status bar = same columns as panel row": the left columns go; the right ones stay).
4. At the minimum window width (780 px) the places still come before the counts (024-fix-1 rule).
5. Menus: a submenu ("Копіювати як…", "Новий файл") shows the usual arrow › on the right, in both themes
   (report 027: no arrow now; likely the 005-fix-2 placeholder font, as for the ticks of 011/019).

## Out of scope
Any other change of texts or colours.

## Acceptance criteria
1. Tests: the verb and the text are drawn as one run with one space (positions, not only strings); elision at the
   end; the right part keeps its x position for rows of different verbs.
2. Probe screenshots before / after in `docs/screenshots/030/`: status bar running, panel with a card, panel with
   two tasks of different verbs, 780 px; a submenu open in dark and light.
3. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   Wait for CI and read the logs before handing in the report.
4. `reports/030.md`.

## Manual checks for the author
1. Copy a big folder: the status bar reads "Копіювання з «…» у «…» · …" with one space after the verb, the same in
   the opened panel.
2. Menu → Новий файл: the arrow › is there.

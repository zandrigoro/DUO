# 021: Transfer panel, card and status bar as in the approved mockup

Status: done (PR #71, accepted 2026-12-09)
Roadmap item: C6, polish of task 020 (copy and move work and are safe; this task changes only how they look and read).
Depends on: 020 (PR #55, merged)
Branch: `task/021-transfer-panel`, new pull request.

## Goal
After a long manual test the author approved a clickable mockup of the transfers panel (2026-12-09).
Build the panel, the conflict card, the list windows, "Подробиці" and the status bar **exactly like the
mockup**. The engine, the counters and the rules of 020-fix-12 stay; texts, layout and where things open
change.

## Context
- The mockup source is in the repo: `docs/design/mockups/transfer-panel.dc.html`. Open it in a text
  editor: the layout is the HTML at the top, all texts and the logic are in `renderVals()` at the bottom
  (one object per scenario: "maky" = 3.1, "backup" = 3.2, "usb" = 3.7, "one" = 3.5, "many" = several tasks
  and results). **The texts in it are the texts to use** (Ukrainian; write English source strings with the
  same meaning and put the Ukrainian ones into `duo_uk.ts`).
- The author's rules behind it (record them in your report as the reasons for the changes):
  1. **Buttons are verbs about the files being copied**, not about the ones that stay: Пропустити,
     Замінити, Зберегти обидва, Замінити лише старіші, Окремою папкою.
  2. **Plain words instead of "змінено / однакові / нові"**: "з однаковими іменами, але іншим розміром
     або датою", "точно такі самі (назва, розмір і дата)", "мають назви, яких там ще немає".
  3. **Nothing changes height** when something opens: lists open in a separate window, never in the panel;
     the panel has no empty space under the card; the status bar always has one height.
  4. **The status bar shows the state and, if something is wrong, the reason**, plus one button to act
     ("Вирішити" / "Переглянути"). The user never has to click to learn what happened.
  5. **In the per-file list, mark only the exceptions**: rows left unmarked follow the button pressed on
     the card.
- `docs/design/transfer-conflicts.md` stays the source for the behaviour (what waits, Trash, groups).
  Where its texts or layout differ from the mockup, the mockup wins.

## Scope
1. **Task row** (one line per task, columns aligned across all rows, same widths):
   `Копіювання | 1 папку, 50 файлів з «Маки» у «Мальви» | 0 Б з 15,0 МБ | 0% | [Скасувати]`.
   - No count of done items while running (bytes and % only). Folders count = folders chosen plus the
     folders inside; files count = all files.
   - Under each row a **3 px bar, the same length for every row**: blue running, green done, red failed.
     The old thick bar goes.
   - Rows and the card share one column (max 760 px, left aligned). A "⌄" at the right of the panel hides it.
   - Queued behind a running task on the same folders: the text ends with "· чекає: ці папки вже в роботі".
   - Finished: the first column becomes "Скопійовано" / "Переміщено" / "Не скопійовано"; the text
     "137 з 250 з «X» у «Y»" (all done: "250 з «X» у «Y»"), plus " · Подробиці" as a link when anything
     was not copied, replaced or saved as "(2)". Failed: red, with the short reason in the text
     ("· 2: немає доступу"). A task that did not start: "Не скопійовано | «Флешка-копія» не можна
     скопіювати саму в себе" (a name, not a path; the full path in the tooltip).
   - "Повторити" only for failures a retry can fix (no access, file in use, disk full, read error), never
     for "into itself" or "target folder gone".
2. **The card** (shown under its row; it closes as soon as a button is pressed):
   - Title, then the facts with the counts as links, then "Що зробити?", then the buttons in two columns:
     button | its outcome in numbers. Button order: Пропустити, Замінити, Зберегти обидва, then
     "Замінити лише старіші" (3.2 only) or "Окремою папкою" (3.1 only). No default button; Enter does
     nothing; Escape cancels the task.
   - Texts: take them from the mockup ("maky", "backup", "usb", "one"). No Trash on the target disk:
     "Старі **буде видалено назавжди**" in bold orange.
   - One file: "Файл «звіт.pdf» уже є в «Documents»", a small grid Новий / Наявний × Розмір / Змінено,
     the larger and the later value in bold, the full path of each in its tooltip; buttons Пропустити,
     Замінити, Зберегти обидва.
   - A grey line at the bottom: "Поки ви не вирішите, у цю папку нічого не копіюється. Escape або
     «Скасувати» нічого не змінюють."
3. **List windows** (separate, non-modal, resizable, remember their size; the rest of DUO stays usable):
   - "[20 файлів]" opens the conflict list: a name filter; a table Назва | Новий (size · date) |
     Наявний (size · date) | Замінити | Пропустити | Обидва. One check box per row at most (they act like
     radio buttons; a second click clears). Each of the three column headers has a check box that marks
     or clears that column for all rows. The larger / later value in bold. Several folders: grouped by
     folder. The table must scroll smoothly with 100,000 rows (model/view, no widget per row).
   - Footer: "Вибрано окремо: N; решта M — за кнопкою на картці" (none marked: "Позначте лише ті файли,
     для яких потрібна інша дія"), [Скасувати] [Готово]. "Готово" is always enabled.
   - After "Готово" the card stays and updates: the fact line "20 файлів з однаковими іменами: для 5 ви
     вибрали окремо (3 замінити, 2 пропустити), решта 15 — за кнопкою нижче"; the question "Що зробити з
     рештою 15?"; each outcome text counts the rest and ends "Інші 5 — як ви вибрали окремо."; "Окремою
     папкою" adds "Ваш окремий вибір тут не діє." If every row is marked, the card has one button,
     "Продовжити", with the summary.
   - "[30 файлів]" (names not in the target) opens a plain window with the names.
4. **"Подробиці"** opens a window with groups, each expandable to its names. Group names from the mockup:
   "Скопійовано як нові", "Скопійовано із заміною (старі в Кошику)" / "(старі видалено назавжди)",
   "Скопійовано із заміною старіших (старі в Кошику)", "Збережено обидва: нові як «назва (2)»",
   "Скопійовано в нову папку «…»", "Не скопійовано: ви пропустили", "Не скопійовано: наявні новіші",
   "Не скопійовано: точно такі самі вже були", "Не скопійовано: уже на цьому місці",
   "Не скопійовано: це не звичайний файл", "Не скопійовано: ви скасували",
   "Не скопійовано: помилка" (each name with its reason). Moves say "Переміщено" / "Не переміщено".
   **The groups that start with "Скопійовано" or "Збережено" add up to the number in the row.**
5. **Status bar** (the window's bottom row): **always the same height**; one message, right aligned, with
   at most one small button after it, also right aligned:
   - nothing happening: "Готово";
   - running: "Копіювання з «Відео»: 47%";
   - waiting for an answer: "Копіювання з «Маки» чекає: файли з однаковими іменами" (orange) + [Вирішити];
   - failed: the reason in red, "Не скопійовано: «Флешка-копія» не можна скопіювати саму в себе" + [Переглянути];
   - finished with details: the row's line, "Скопійовано 30 з 50" + [Переглянути].
   The button opens the panel (also when hidden with ⌄) at that task. Long text is cut with "…", full text
   in the tooltip. This replaces "Передачі: щось не вдалося" and "Потрібне рішення".
6. All strings through `tr()`; Ukrainian plural forms in `duo_uk.ts`; remove strings that are no longer used.

## Out of scope
Thumbnails in the lists, file comparison, bulk rename, merge tools (later tasks). Engine changes, unless a
text needs a counter that does not exist yet (then add only that counter, with a test).

## Acceptance criteria
1. Probe scenes (light and dark, 780×560 and wide) for: 3.1 card, 3.2 card, 3.7 card, one file, conflict
   list (with some rows marked), the card after "Готово" with 5 of 20 marked, "Подробиці", several rows
   (running, queued, done, failed, not started), each status bar state. Screenshots in `docs/screenshots/021/`.
2. Probe checks: the status bar height is the same in every state; the panel height does not change when
   a list window opens or closes; no empty space below the card (panel height = content); all task rows
   have bars of the same length.
3. Text tests: every button text and outcome text of the mockup scenarios, in Ukrainian and English;
   "Подробиці" groups add up to the row's number for copy and move.
4. Core/queue tests: unmarked rows follow the card button; marked rows keep their choice; "Окремою
   папкою" ignores the marks; all rows marked → one "Продовжити".
5. The conflict list scrolls 100,000 rows with no frame over 33 ms (probe, like 008).
6. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
7. `reports/021.md`.

## How to verify
- `cmake --build build --config Release` and `ctest --test-dir build -C Release --output-on-failure`.
- The transfer probe with the screenshot log (as in 020).
- Compare each screenshot with the same scenario in the mockup.

## Manual checks for the author
1. Copy a date folder into the wrong flower folder: the card, then "20 файлів", mark 5, "Готово", press a button.
2. Hide the panel with ⌄ while a card waits: the status bar says why and "Вирішити" brings it back.
3. Copy a folder into itself: the status bar says the reason in red without a click.

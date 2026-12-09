# 024: Status bar, "why" in one line, and quieter panel (mockup v2)

Status: done (PR #77, accepted 2026-12-10)
Roadmap item: C6, polish of tasks 021 and 022 after the author's manual test (2026-12-09 evening).
Depends on: 022 (PR #73, merged). Do it after 023 (selection) if 023 is still open; both touch the window
bottom but not the same code.
Branch: `task/024-status-bar-and-results`, new pull request.

## Goal
The author tested 021/022 and found: "Скопійовано 0 з 1" (a zero without a reason), buttons that open a
panel which repeats what the status bar already says, a panel that opens by itself for a plain delete,
only "Готово" after a delete, a status bar that shows little during a big copy, repeated copies of a
folder that silently do nothing, and finished rows piling up. He approved **mockup v2**
(`docs/design/mockups/transfer-panel.dc.html`, replaced in this task's docs PR). Build it exactly.

## Context
- Open the mockup in a text editor: layout at the top, all texts and logic in `renderVals()`. Scenarios:
  maky, backup, usb, one, **same** (folder already there, everything identical), **big** (long copy
  running), many, **del**, **movesame**, **self**, **samefolder**. **Its texts are the texts to use**
  (English source strings with the same meaning, Ukrainian in `duo_uk.ts`).
- Author rules (record in DECISIONS by the manager, quote in your report):
  1. The panel **opens by itself only when DUO needs an answer** (a card). Never for progress, results or
     errors.
  2. **One toggle**, an icon only (chevron up / down, tooltip "Розгорнути панель" / "Згорнути панель"),
     in the **right corner of the status bar**, always the same place. The ⌄ button on the panel is
     removed. The toggle is shown only when the panel holds something the status bar does not (a waiting
     card, or more than one task). "Вирішити" and "Переглянути" are removed.
  3. **Actions of the message sit right after its text** ("Скасувати", "Подробиці"), not in the corner.
  4. **Never a zero, always why, in the line itself.** Nothing done: "Не скопійовано …: reason". Part done
     with one or two reasons: "Скопійовано 30 з 50 · 20 ви пропустили". "Подробиці" (a link right after
     the text, opens the existing window) only when the reasons do not fit in one line (three or more
     groups). Results name the file when there is one: "Видалено в Кошик: «ПРОЧИТАЙ МЕНЕ.txt»". The word
     "Готово" alone is never shown.
  5. **While one task runs, the status bar shows the same columns as the panel row**: dot, kind, what
     (N папок, N файлів з «X» у «Y»), bytes, percent, time left ("ще ~2 хв"), "Скасувати". Same column
     widths and left edge as the panel row, so the two line up when the panel is open. Several tasks: kind
     "N завдання", total bytes, total percent, time left, and the toggle. A 2 px progress line on the top
     edge of the status bar. Numbers use tabular (same-width) digits.
  6. **State dots** (8 px) before the status text and before each panel row: blue running, orange waiting,
     green done, red failed.
  7. Only the **last finished** task stays in the panel; older finished rows leave.
  8. A task that did not start (folder into itself) has **no progress line**; text: "Не скопійовано:
     папку «Image» не можна скопіювати в саму себе".
  9. Card button texts: "скопіюються як «назва (2)»" (move: "перемістяться як …"), "Наявні лишаться без
     змін". Card look as in the mockup: each choice is one wide button holding its label and explanation,
     the whole row highlights on hover. No coloured stripe, no "?" icon (later, with themes).
- New behaviour (small, in Core):
  a. **Folder already there and everything inside is exactly the same** (no new, no different files):
     card "Папка «03» вже є в «7777», і все в ній точно таке саме (396 файлів: назва, розмір і дата)." with
     **Окремою папкою** (copies as «03 (2)») and **Пропустити**. Results: "Скопійовано 396 файлів у нову
     папку «03 (2)»" / "Не скопійовано: «03» уже є в «7777», усе точно таке саме". If anything differs,
     the normal card (unchanged).
  b. **Move, same file already in the target** (decision of 2026-12-09 stays: source removed): the line says
     so: "Переміщено «Фото 4.jpg» · такий самий файл уже був у «Літо», зайву копію прибрано".
  c. **F5 / F6 when both panes show the same folder**: no refusal. An inline box in the active pane asks
     for a new name, prefilled "<name> (2)" (first free number) with the name part selected; Enter copies
     next to the original, Escape cancels ("Не скопійовано: ви скасували"). Several items selected: each gets
     "(2)" without asking. F6 into the same folder stays a refusal with the reason ("Не переміщено: це та
     сама папка"). This is the "Copy as…" box of the later clipboard task, in its first, simplest form.

## Out of scope
Themes, colour stripes, icons on cards; "Copy as…" from the clipboard; undo.

## Acceptance criteria
1. Tests (Core): result text for every row of the outcome table (design section 7 plus a, b above):
   none contains " 0 " as a count or the word "Готово"; one-reason and two-reason results are one line;
   three groups or more set "has details".
2. Tests: identical-folder card (a) and both its results; move-same text (b); same-folder F5 creates
   "<name> (2)", then "(3)"; F6 same folder refused with the reason.
3. Tests (UI model): panel auto-opens only for a card; toggle visible only with a card or 2+ tasks; one
   finished row kept.
4. Probe: status bar height identical in every scenario; the status bar columns line up with the panel row
   columns (x positions equal within 1 px) at 780 px and at a wide window.
5. Screenshots (light and dark, 780×560 and wide) of every mockup scenario in `docs/screenshots/024/`.
6. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
7. `reports/024.md`.

## Manual checks for the author
1. Copy one file over an existing one and press Пропустити: the line says why, no zero, no button.
2. Delete one file: the panel stays closed, the line names the file.
3. Copy a big folder: the status bar shows everything; open the panel with ⌃ and see the columns line up.
4. Copy the same folder twice: the second time DUO asks "Окремою папкою / Пропустити".
5. Both panes in the same folder, F5: the name box with "(2)".

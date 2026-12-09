# 023: Select several items

Status: done (PR #76, accepted 2026-12-10)
Roadmap item: C6 "base selection". Later: 024 Ctrl+Z / Ctrl+Y, 025 clipboard and "Copy as…".
Depends on: 022 (PR #73)
Branch: `task/023-selection`, new pull request.

## Goal
Today both lists select **one item only** (found in 022's report). So F5, F6 and Delete work on one
file at a time. This task adds the selection every file manager has, in the table and in the icon view,
and makes F5 / F6 / Delete act on all selected items (Core, the queue and the texts already handle many).

## Context (author's feature inventory, section 5, "Виділення", quoted)
"Лишаємо: **Ctrl+A**, зняти виділення (**Esc** або **клік по порожньому місцю**), **Пробіл перемикає
поточний файл**. Додаємо: **інвертувати (Ctrl+Shift+A)**; виділити й зняти за маскою (наприклад *.jpg);
**виділення ґумкою з порожнього місця**; необов'язкові прапорці-галочки біля файлів; **кількість
виділеного й сумарний розмір у рядку стану** (також у пошуку). Миша за замовчуванням стандартна: **лівий
клік виділяє один, Ctrl+клік додає, Shift+клік діапазон; правий клік одразу відкриває контекстне меню
(невиділений файл спершу виділяється)**. Налаштування «Виділення правою кнопкою (як у Total Commander)» …"

## Scope
1. Mouse: click selects one; Ctrl+click adds/removes; Shift+click selects the range from the anchor;
   Ctrl+Shift+click adds the range; rubber band from empty space (Ctrl keeps the old selection). A click on
   empty space clears the selection.
2. Keys (physical keys, also in the Ukrainian layout): Shift+↑/↓/PgUp/PgDn/Home/End extend; Ctrl+↑/↓ move
   the focus without changing the selection; **Space** toggles the focused item and moves down one row
   (as in Total Commander); **Ctrl+A** all; **Ctrl+Shift+A** invert; **Esc** clears (only when nothing else
   uses Esc: an open editor, popup or question takes it first).
3. ".." / parent row is never selected (Ctrl+A skips it).
4. The pane status line shows, while something is selected: "Вибрано 12 з 340 · 48,2 МБ" (folders count
   as items; their size is not counted and the text says so in the tooltip: "Розмір папок не враховано").
   Nothing selected: the line as today.
5. F5, F6, Delete, Shift+Delete act on all selected items; with nothing selected, on the focused item
   (as today). F2 with several selected renames the focused one (bulk rename is a later task).
6. The selection survives a refresh of the folder (items that are gone drop out), sorting and a switch
   between table and icon view. A change of folder clears it.
7. Speed: Ctrl+A and invert on 100,000 items finish under 100 ms; the status line updates at most 10 times a
   second while a rubber band moves.

## Out of scope
Select by mask, check boxes next to files, "right button selects" setting, context menus (later tasks).

## Acceptance criteria
1. Tests (model level): every key and mouse rule above, in both views; parent never selected; selection kept
   on refresh / sort / view switch, cleared on folder change.
2. Test: F5 with 3 files and 1 folder selected makes one task with 4 sources; Delete likewise.
3. Probe: Ctrl+A and invert on 100,000 items, times in the report; status line text checked.
4. Screenshots (light and dark, 780×560 and wide): table and icons with several items selected, the
   status line.
5. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
6. `reports/023.md`.

## Manual checks for the author
1. Ctrl+click three files, F5: one task with three files.
2. Space on five rows, then Delete: five items in the Recycle Bin.
3. Ctrl+A in a big folder: the status line shows the count and size at once.

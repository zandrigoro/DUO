# 031: Drag and drop (part 1): between panes, onto folders, with other programs

Status: done (PR #102, accepted 2026-12-11)
Roadmap item: C7 Drag and drop.
Depends on: 030 (PR #98); uses the data of 026 (`makeClipboardFiles()` / `readClipboardFiles()`).
Branch: `task/031-drag-and-drop`, new pull request.

## Goal
Drag files with the mouse: between the two panes, onto a folder in a list, out to Explorer / Finder / other
programs and in from them. Copy or move by the usual rule, with a hint at the cursor.

## Context (author's feature inventory, "Перетягування", quoted)
"Той самий диск: переміщення, інший диск: копіювання; Ctrl примусово копіює, Shift примусово переміщує; біля
курсора підказка «Копіювати» або «Перемістити». Між панелями за тим самим правилом; скидання на папку кладе файли
в неї. Скидання на вкладку: вона відкривається за секунду, далі можна скинути у її папку. Із зовнішніми
програмами в обидва боки … Дерево каталогів: перетягування з дерева і в дерево (вузол підсвічується, згорнуті
вузли розкриваються самі за секунду, дерево прокручується біля краю). Скидання на сегмент адресного рядка кладе
файли в цю папку. Скидання поза папкою нічого не робить; підтвердження немає, захист — Ctrl+Z."

This task: everything except the tree, tabs and address segments (task 032).

## Scope
1. **Start a drag** from the table and the icon view: the selected items (rule of 023: the item under the mouse
   if it is not selected). A drag starts only after the system's drag distance, so a click or a rubber band
   (023) still works as now. The picture under the cursor: the item's icon and, for several, the count.
2. **Drop inside DUO** onto the other pane (into its shown folder), onto a folder row or tile of either pane
   (into that folder; the row is highlighted while the cursor is over it), onto empty space of a pane (its folder).
   It starts an ordinary queue task: the conflict card, status bar line and Ctrl+Z of F5 / F6.
3. **Copy or move:** same disk = move, another disk = copy; Ctrl forces copy, Shift forces move; the hint near the
   cursor says "Копіювати" or "Перемістити" (the system's own drop hint where the system draws it, plus the
   folder name when over a folder: "Перемістити в «Фото»"). The effect changes live when Ctrl/Shift is pressed
   or released during the drag.
4. **Not allowed:** onto the item itself, into its own folder (a move there does nothing; the cursor shows "no"),
   a folder into itself or its subfolder. Dropping where it is not allowed does nothing, without a message.
   Esc cancels the drag.
5. **Out to other programs:** the same data as Ctrl+C / Ctrl+X of 026 for the system (URLs + Preferred DropEffect /
   gnome / kde formats), so Explorer, Finder, Linux file managers, mail and chat programs take the files. When
   the other program moves the files, DUO's panes refresh (watching of 015). Check the Open-check of ROADMAP:
   "window freeze while Explorer copies after a drop": DUO must stay alive while Explorer copies.
6. **In from other programs:** files dropped from Explorer etc. go through the queue (as Ctrl+V from another
   program in 026), with the same copy/move rule and keys.
7. Keys by physical key; the drag works the same in the Ukrainian layout.
8. From `docs/POLISH.md` (same code path as a drop from another program): paste / drop of 100,000 files from
   another program, target 200 ms to the line and 50 ms gap (029: 265 / 160 ms); read the Windows clipboard /
   drop data directly if that is what it takes. Remove the item from POLISH.md when done.

## Out of scope
Drag onto tabs, the tree and address segments; auto-scroll and spring-loaded folders (task 032); archives.

## Acceptance criteria
1. Tests (Core): the effect for same disk / other disk / Ctrl / Shift; refused targets (self, own folder for a
   move, a folder into itself); the queue task made from a drop.
2. Tests (window, offscreen): drag start distance does not break click, double-click and rubber band; drop onto a
   folder row, onto the other pane, onto empty space; highlight on and off; Esc.
3. On Windows for real: DUO → Explorer (copy and move), Explorer → DUO (copy and move, Ctrl and Shift), DUO stays
   responsive while Explorer copies a big drop; a drop into an e-mail or chat window if one is installed (say which).
4. Bulk numbers of scope 8 before and after.
5. Screenshots in `docs/screenshots/031/` (hint near the cursor, highlighted folder row).
6. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   Wait for CI and read the logs before handing in the report.
7. `reports/031.md`.

## Manual checks for the author
1. Drag a file from the left pane to the right one: it moves (same disk); with Ctrl held it is copied; the hint
   near the cursor says which.
2. Drag a file onto a folder in the list: it goes into that folder; Ctrl+Z brings it back.
3. Drag files from DUO to Explorer and back; to a flash drive (copy).

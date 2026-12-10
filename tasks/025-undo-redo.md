# 025: Ctrl+Z and Ctrl+Y (undo and redo of file actions)

Status: done (PR #82, accepted 2026-12-10)
Roadmap item: C6 "multi-level Ctrl+Z".
Depends on: 024 (PR #77, merged).
Branch: `task/025-undo-redo`, new pull request.

## Goal
DUO asks almost nothing before copy, move, rename, new folder and delete to the Trash, because these must be
undoable. This task makes them undoable: **Ctrl+Z** takes back the last action, **Ctrl+Y** does it again,
many steps in a row.

## Context (author's feature inventory, section 5, quoted)
"Ctrl+Z скасовує кілька дій поспіль (кілька десятків), Ctrl+Y повторює. Пункт меню й підказка називають
дію («Скасувати: перемістити 12 файлів»). Скасовуються: перейменування, створення папки, переміщення,
копіювання (скопійоване видаляється), видалення в кошик (повернення з кошика); остаточне видалення скасувати
не можна, тому воно з підтвердженням. Масова дія … є одним кроком історії … Якщо скасувати неможливо (файл
змінився, диск відключено), програма пише причину."
"Після дії коротке повідомлення («Переміщено 12 файлів») з кнопкою «Скасувати»."

Author decisions (2026-12-10, record in your report):
- Undo of a copy moves the copies **to the Trash**, not deleted for good (where the disk has no Trash: the undo
  asks once, like Shift+Delete, with "назавжди").
- The history lives while DUO runs (not saved to disk). **50 steps.**
- One history for the whole window (both panes, all tabs), like Explorer.

## Scope
1. **Core: `ActionHistory`** (Qt Core only), one step per finished task: copy, move, rename, new folder,
   delete to the Trash, copy beside (024). A step stores what is needed to reverse it: for each item the
   source, the target, and for replaced or deleted files the path in the Trash (`moveToTrash` already returns
   it: `where`). A task with a part done records only the done part. A step for a task that failed as a whole
   is not recorded. Final delete (Shift+Delete, no-Trash disks) is not recorded and clears nothing.
2. **Undo** runs as a task in the transfer queue (progress, cancel, result line like any other task):
   - rename: back to the old name;
   - new folder: removed if still empty, else "Не скасовано: у папці «…» вже є файли";
   - move: items moved back (same rules as a move, fast rename on the same disk); a replaced file that went
     to the Trash comes back to its place;
   - copy: copies to the Trash; replaced files come back from the Trash;
   - delete to the Trash: items come back from the Trash to their place.
3. **Checks before undoing each item** ("always why"): the item must still be where the step left it and
   unchanged (size and modification time as recorded); the place to return to must be free. Items that fail
   the check are left as they are and named with the reason in the result line ("Скасовано 11 з 12 ·
   «звіт.pdf» після цього змінено"). Nothing is overwritten by an undo.
4. **Redo** (Ctrl+Y, and Ctrl+Shift+Z) repeats an undone step with the same checks. A new action after an undo
   clears the redo steps.
5. **Status bar**: after a finished action that can be undone, the result line gets the link "Скасувати" right
   after its text (same look as "Подробиці"; one colour rule of 024-fix-2). It stays with the line. The result of
   an undo has "Повторити дію" (redo). The tooltip and the menu item name the step: "Скасувати: перемістити
   12 файлів" / "Повторити: перемістити 12 файлів".
6. **Menu**: "Скасувати" and "Повторити" in the main menu with their keys and names; disabled with the tooltip
   "Нічого скасовувати" when the history is empty.
7. **Keys** by physical key (work in the Ukrainian layout). Ctrl+Z inside an edit field (F2 rename, address bar,
   name box) stays the field's own undo.
8. Undo of an undo-in-progress: Ctrl+Z while an undo task runs does nothing and the status bar says why.

## Out of scope
Saving the history to disk; undo for tabs, layout or settings; undo of bulk rename (later task, will plug in
as one step).

## Acceptance criteria
1. Tests (Core): undo and redo of each kind of step; replaced files return from the Trash; partial tasks; an
   item changed after the action is skipped with the reason; the place taken is skipped; 50-step limit; new
   action clears redo; final delete not recorded.
2. Tests: on a disk without a Trash, undo of a copy asks "назавжди" first (fake file system).
3. Probe: copy 3 files, Ctrl+Z, Ctrl+Y; move a folder, Ctrl+Z; delete to Trash, Ctrl+Z (the real Trash on the
   CI machine where possible); status bar texts checked; screenshots in `docs/screenshots/025/`.
4. CI green on Windows, Linux and macOS: 0 "error:", 0 "warning:", 0 "not ok", every "# SKIP" with a true reason.
   Build with Clang warnings in mind (`-Wunused-private-field`, `-Wunused-lambda-capture`).
5. `reports/025.md`.

## Manual checks for the author
1. Move 12 files to the other pane, press Ctrl+Z: they are back; Ctrl+Y: moved again.
2. Delete a file to the Recycle Bin, press "Скасувати" in the status bar: it is back.
3. Copy a file, open the copy and change it, then Ctrl+Z: the copy stays, the line says why.

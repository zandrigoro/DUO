# 022: Delete to Trash, rename, new folder

Status: done (PR #73, accepted 2026-12-09)
Roadmap item: C6 (file operations), next part after 020/021. Later: 023 Ctrl+Z / Ctrl+Y, 024 clipboard and "Copy as…".
Depends on: 021 (PR #71)
Branch: `task/022-delete-rename-new-folder`, new pull request.

## Goal
The three everyday file actions that are still missing: **delete** (to the Trash by default), **rename**
one item in place, and **create a folder** in place. No confirmations where the action can be undone;
one clear confirmation where it cannot. Every outcome is reported the 021 way (status bar: state and
reason, one button).

## Context (author's feature inventory, section 5, quoted)
- "Копіювати, перемістити, видалити (у кошик), перейменувати … **Видалення в кошик на всіх ОС; де кошика
  немає (мережеві диски, флешки, сервери), попередження про остаточне видалення з підтвердженням.**"
- Confirmations: "За замовчуванням не питаємо про копіювання, переміщення, перейменування й створення
  папки: усе це скасовується. **Питаємо лише там, де скасувати неможливо** чи наслідки великі: остаточне
  видалення (не в кошик, а також мережеві диски, флешки, сервери) … переміщення й видалення в кошик,
  навіть понад 100 файлів, не питаємо: захист Ctrl+Z. **У кожному такому вікні прапорець «більше не
  питати»**; один перемикач у налаштуваннях повертає підтвердження всіх дій."
  (Ctrl+Z itself is task 023. This task must leave what 023 needs: every action reports exactly what it
  did — paths before and after.)
- New folder: "«Нова папка» … створює папку одним кліком … **Ctrl+Shift+N створює папку** … **Нова папка
  чи файл створюється одразу з ім'ям у режимі редагування, без діалогу, у поточній папці.**"
  ("Новий файл ▾" with templates is a later task.)
- Keys (classic file manager style, inventory "Гарячі клавіші"): **F2** rename, **F7** new folder,
  **Delete** to the Trash. Physical keys, as all DUO keys (they must work in the Ukrainian layout).
- Bulk rename (Ctrl+M, F2 on several items) is a later task. In this task F2 with several items selected
  renames the focused one.
- Author's rules from 020/021 that apply: status bar shows the state and the reason, one button
  ("Переглянути"); words a beginner understands; nothing changes height; no default button in a question
  that can lose data.
- The Trash calls exist since 020-fix-12 (`TransferFileSystem::hasTrash`, `moveToTrash`).

## Scope
1. **Delete (Delete key):** the selection of the active pane (or the focused item) goes to the Trash.
   - No question. It runs as a task in the transfer queue (kind "Видалення"), so thousands of files do
     not block the window: row "Видалення | 1 папку, 120 файлів з «X» у Кошик | % | Скасувати".
     A small delete (for example under 0.5 s) may finish before the row appears; then only the status bar
     speaks.
   - Result in the status bar: "Переміщено в Кошик: 3 файли і 1 папку". A failure: the reason
     ("Не видалено: «звіт.pdf» відкритий в іншій програмі") + [Переглянути].
   - **No Trash on that disk** (removable on Windows, network share, …): the one allowed question, a small
     window: "На «E:» немає Кошика. 3 файли і 1 папку буде **видалено назавжди**." Buttons
     [Видалити назавжди] [Скасувати]; no default button (Enter does nothing, Escape cancels); a check box
     "Більше не питати". 
   - **Shift+Delete** = delete for good, with the same question ("…буде **видалено назавжди**. Це не можна
     скасувати."), also on disks with a Trash.
   - The ".." / parent item is never deleted; a pane's own shown folder is never deleted.
2. **Rename (F2, or a slow second click on the name like Explorer):** the name cell becomes an editor in
   place.
   - The name without the extension is selected (folders: the whole name). Enter commits, Escape cancels,
     a click elsewhere commits.
   - Wrong names never close the editor with a dialog: a small red line under the editor says why
     ("Така назва вже є в цій папці", "Символ «:» не можна використати в назві на цьому диску", "Назва не
     може бути порожньою"), and Enter does nothing until it is fixed. Rules per target disk (Windows names:
     `<>:"/\|?*`, trailing space or dot, CON/PRN/AUX/NUL/COM1…; Unix: `/` and NUL).
   - A change of letter case only ("photo.jpg" → "Photo.jpg") works on Windows and macOS too.
   - Changing the extension: allowed, no question (it can be undone with 023).
   - Rename is instant (not a queue task). After it the item stays selected and in view.
3. **New folder (F7 and Ctrl+Shift+N):** a folder "Нова папка" is created at once in the shown folder
   ("Нова папка (2)" if taken), it appears selected with its name in the rename editor (point 2).
   Escape keeps the name "Нова папка"; Enter keeps the typed one.
4. All three are commands in the one command catalog (names, keys), so they can later appear in menus and
   the command search. Strings through `tr()`, Ukrainian plurals in `duo_uk.ts`.
5. Core: the actions and their results live in Core (Qt Core only); OS calls through the Platform layer.
   Each finished action keeps a record (kind, items, paths before/after, Trash or permanent) for 023.

## Out of scope
Ctrl+Z / Ctrl+Y (023), the "Скасувати" button in the done notice (023), bulk rename, "Новий файл ▾" and
templates, drag and drop, context menus (unless one already exists: then add the three items).

## Acceptance criteria
1. Core tests: delete to Trash (fake Trash) of files, folders, links (the link goes, not its target),
   a read-only file; a file in use (Windows) fails with its reason and the rest goes on; cancel in the
   middle; no-Trash disk → the question is asked, nothing deleted before "Видалити назавжди".
2. Rename tests: invalid names per OS, name taken (also case-insensitive on Windows/macOS), case-only
   rename, extension change, rename of a folder that is open in the other pane (that pane follows the new
   name).
3. New folder tests: "Нова папка", "Нова папка (2)", "(3)"; created in a read-only folder → the reason in
   the status bar.
4. Keys work in the Ukrainian layout (physical keys test, like 013).
5. Probe screenshots (light and dark, 780×560 and wide): the rename editor with a red reason line, the
   new folder in edit mode, the delete row, the no-Trash question, the status bar after each action.
6. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
7. `reports/022.md`.

## How to verify
- `cmake --build build --config Release`; `ctest --test-dir build -C Release --output-on-failure`.
- The probes with the screenshot log.

## Manual checks for the author
1. Delete a few files with Delete; find them in the Recycle Bin.
2. Delete a file on a USB stick: the question says "назавжди"; Escape keeps the file.
3. F2 on a file, type a name with ":" — the red line; fix it, Enter.
4. F7 twice in the same folder: "Нова папка" and "Нова папка (2)", each ready to type a name.

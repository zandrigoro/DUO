# 020-fix-12: safe folder conflicts, short result line with "Подробиці"

Status: open
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Why (author, 2026-12-09)
1. A repeated copy of an empty folder said "Нічого не змінено": no reason. Rule: **whenever DUO does
   not do what was asked, the user can see why.**
2. The result line became too busy. The author wants **"Скопійовано 137 з 250 · Подробиці"**, and the
   reasons behind the link.
3. The "photographer" case: `Мальви/9.12.2026` has 1.png–20.png; he copies `Маки/9.12.2026` (1.png–50.png)
   into `Мальви` by mistake. Today the folder merges silently, 21–50 are copied at once among the
   mallows, and two of the answers ("Нові", "Новіші з двох") destroy 20 mallow photos for good. No answer
   gives "poppies in a separate folder", and "Скасувати" leaves 30 poppies behind.

The full design is `docs/design/transfer-conflicts.md`, sections 2, 3, 4, 7 and 8 (rewritten
2026-12-09, approved by the author). Read them first; this task lists what to build.

## Scope
1. **A folder with a question waits** (section 2): no object goes into a folder that has at least one
   different file inside (any depth) until the answer. Everything else goes on at once.
2. **The card** (section 3), with each button's outcome written next to it in numbers:
   - 3.1 (no same files in that folder): Окремою папкою / Замінити N / Залишити наявні N / Зберегти обидві;
   - 3.2 (also same files): Оновити до новіших / Залишити наявні / Зберегти обидві;
   - 3.3, 3.4 (several folders: one card, list grouped by folder, a choice per folder), 3.5 (one file: as now);
   - 3.6: the counts are links. "[N файлів]" (different) opens the list of section 4, which replaces
     the "Вирішити для кожного…" link; "[N файлів]" (new) opens a plain list of names. No names on the card;
   - 3.7: no Trash on the target disk -> the outcome says "видалено **назавжди**".
   - "Окремою папкою": the whole incoming folder is written next to the existing one as "name (2)".
3. **Replaced files go to the Trash** (section 8), through a new Platform interface (Windows: shell
   recycle API; macOS: `NSFileManager trashItemAtURL` or `QFile::moveToTrash`; Linux: freedesktop trash,
   `QFile::moveToTrash` is acceptable if it does what the spec says). Tell before the task starts whether the
   target disk has one; no Trash -> delete, as today.
4. **Result line and "Подробиці"** (section 7): the short line; "Подробиці" opens a list grouped by
   reason, each group opens to its names; every chosen object is in exactly one group.
   - Counters needed for the groups: replaced (trash / deleted), "(2)" (both / name taken), already there
     (files; folders only when nothing new went into them, any depth), same place (files and folders),
     kept existing, existing newer, not a regular file, cancelled, failed.
   - Remove "Nothing changed" and the old multi-part line strings from the code and both `.ts` files.
5. **Not a regular file** (pipe, socket, device on Linux and macOS): detect before opening through the
   Platform layer (`lstat`: not `S_ISREG`/`S_ISDIR`/`S_ISLNK`), count it, never open it.
6. Ukrainian plurals in `duo_uk.ts` for every new string. All strings through `tr()`.
7. The design document is the manager's: do not edit it. If something in it cannot be built as written,
   say so under "Blocked" in the report; do not change the behaviour silently.

## Out of scope
Thumbnails in the list (later, with the own tile view). Ctrl+Z (task 022).

## Acceptance criteria
1. Core tests for the photographer case, copy and move (one disk and across disks): before the answer
   nothing is in `Мальви/9.12.2026` except the 20 old files; then each answer gives exactly the numbers on
   its button (Окремою папкою: 50 in "9.12.2026 (2)", mallows unchanged; Замінити: 50 poppies, 20 mallows in
   the Trash; Залишити наявні: 20 mallows + 30 poppies; Зберегти обидві: 70); cancel: nothing changed.
2. Core test for the backup case (3.2): 5000 same, 12 newer, 3 of them older in the target, 40 new ->
   "Оновити до новіших" replaces 9, keeps 3, adds 40; the outcome text says "9 … 3 наявні новіші".
3. Core test for several folders (3.4): per-folder choices applied to the right folder.
4. Trash: on a disk with a Trash the replaced file is in it (test through a fake Platform implementation,
   plus one real test per OS where CI allows; a skip needs a true reason); without one it is deleted and the
   card text says "назавжди".
5. Result tests: every group of section 7 for copy and move; "Скопійовано 250", "Скопійовано 137 з 250 ·
   Подробиці", "Скопійовано 50 у «9.12.2026 (2)»", "Не скопійовано нічого · Подробиці"; an empty folder copied
   twice -> "Не скопійовано нічого", group "Уже були: 1 папка"; no line contains " 0" or "Nothing changed".
6. Invariant test: for every case above and mixes of them, each chosen object is in exactly one group.
7. FIFO on Linux and macOS: skipped, counted, the task does not hang (test with a time limit).
8. Screenshots (light and dark, 780 px and wide) of cards 3.1, 3.2, 3.5, the list, and "Подробиці".
9. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok";
   every "# SKIP" has a true reason.
10. Section "020-fix-12" in `reports/020.md`.

## Manual checks for the author
1. The photographer case on your disk: copy one date folder into the wrong flower folder; check the card
   and each button's result. Then the same with F6.
2. Copy a folder to a backup folder twice after editing two files: the card offers "Оновити до новіших".
3. Replace a file and find the old one in the Recycle Bin.
4. Copy an empty folder twice: "Не скопійовано нічого · Подробиці" -> "Уже були: 1 папка".

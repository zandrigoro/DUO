# 034: Crash on quit, a new file by its name, and changing the extension

Status: done (PR #111, accepted 2026-12-11)
Roadmap item: bug fix + polish (author's rule: small fixes go as one batch).
Depends on: 033 (PR #108).
Branch: `task/034-quit-crash-and-new-file`, new pull request.

## Goal
DUO must close cleanly every time, a new file is made by typing its name in the pane, and the extension is quick to
change. Three items, one pull request.
Run only the probe scenes they touch (`docs/WORKFLOW.md`). Remove the items from `docs/POLISH.md` when done.

## Items
1. **Crash on quit** (report 033): DUO ends with 0xC0000005 (Windows) / exit 139 after the shots probe, the bulk probe
   and a plain close of the window (WM_CLOSE). `origin/main` before 033 does the same, so it is older; the cause was not
   looked for.
   - Find the cause first (a debugger, a dump, or `QT_FATAL_WARNINGS`, ASan on Linux/macOS if it helps) and write it in
     the report: which object, which thread, in what order. Likely places to look: worker threads or the thread pool
     still running while windows and models are destroyed (transfer queue, folder watching, counting, clipboard
     reading of 033, icon or font warm-up threads), objects deleted twice, a static that outlives `QApplication`.
   - Fix the cause, not the symptom: no `_exit()`, no `TerminateProcess`, no skipping destructors.
   - The saved state (`state.json`: tabs, history, settings) is written before anything is torn down, and it is whole
     after a close in every case below.
   - Quit while transfers run or wait (author, 2026-12-11): DUO asks first, in the style of the conflict card: "Copying
     is still running: 3 of 12 GB" / "Копіювання ще триває: 3 з 12 ГБ" (several tasks: count them, by `docs/TEXTS.md`)
     with "Stop and close" / "Зупинити й закрити" and "Don't close" / "Не закривати" (default; Esc = Don't close).
     Stop and close stops the tasks as Cancel does, nothing half-written is left under the final name (the temporary
     file of the copy is removed), then DUO closes cleanly. With nothing running, DUO closes at once with no question.
     The same for a system shutdown or log-off (Windows `WM_QUERYENDSESSION`): the tasks stop, nothing is left
     half-written.
   - A test that starts the real window, does a few actions (open a folder, start and finish a copy, paste, open the
     panel), closes it and checks the exit code is 0 on all three systems. Plus the same with a copy still running.
2. **New file by its name** (author, 2026-12-11; replaces the "Новий файл" submenu of task 027):
   - One command "New file" ("Новий файл") in the Menu, key **Shift+F7** (pairs with F7 = new folder; this is the key
     shown in the Menu) and **Shift+F4** too (Total Commander users). Physical keys, from the command catalog.
   - It opens the name editor right in the pane (the rename editor of 022) with "New file.txt" / "Новий файл.txt" in it
     and only the part before ".txt" selected. Typing replaces that part, so "нотатки" gives "нотатки.txt".
   - The name in the box is taken exactly as it is (author, 2026-12-11): the user may change ".txt" to any extension
     ("report.md", "list.csv"), and a user who deletes ".txt" gets a file with no extension. DUO never adds an
     extension by itself. A name ending in a dot or of spaces only is refused with the reason, as rename does.
   - If the system has a template for the extension, the file is made from it, so it opens without a "damaged file"
     error: Windows "ShellNew" of the Explorer "New" menu (`HKCR\.ext\...\ShellNew`: `NullFile`, `FileName`, `Data`),
     Linux the XDG Templates folder (`xdg-user-dir TEMPLATES`, a file of the same extension), macOS none. Otherwise the
     file is empty (0 bytes). Template lookup goes behind the Platform layer (one interface, one implementation per
     OS). Never run a `Command` value of ShellNew.
   - **The file is created only on Enter**, when the extension is known (this changes 027, which created an empty file
     first and then renamed it: an empty file renamed to ".docx" would not open in Word). Until Enter the pane shows
     a placeholder row with the editor; Esc removes it and leaves nothing on disk. Created through a temporary name and
     a rename without overwrite, as in 027; the new file is selected; one Ctrl+Z step removes it.
   - A taken name: if the user left "New file.txt" untouched, "(2)" goes before the extension as now. If the user typed
     the name, nothing is created under another name: the editor stays open with the reason ("“report.md” already
     exists in this folder") so the user can change it.
   - A name with a path separator ("/" or "\") is refused with the reason (no folders are made from here).
   - A name that makes the file hidden (".gitignore" on Linux/macOS while hidden files are not shown): the file is
     still created, and the line says so: "Created the file “.gitignore”: it is hidden" / "Створено файл «.gitignore»:
     він прихований".
   - Status line by `docs/TEXTS.md`: "Created the file “report.md”" / "Створено файл «report.md»"; a failure "Could not
     create the file: reason".

3. **Change the extension** (author, 2026-12-11). The same rename editor of 022, with the whole name in it, but only
   the extension selected (without the dot), so typing "md" + Enter turns "a.txt" into "a.md":
   - **Shift+F2** (F2 renames with the part before the extension selected, as now; physical key, command catalog,
     shown in the Menu next to "Rename").
   - A **slow click on the extension** in the "Ext" column, by the same rules as the slow click on the name (not a
     double click, not with Ctrl/Shift, not while dragging).
   - What the extension is matches the "Ext" column: the part after the last dot ("archive.tar.gz" → "gz"); a name
     that starts with its only dot (".gitignore") has none. No extension: the cursor at the end of the name. A folder:
     as F2.
   - A change of letter case only ("photo.JPG" → "photo.jpg", also by F2) must work on case-insensitive disks (Windows,
     default macOS): rename through a temporary name if the system needs it, never "that name is already used".
   - Several items selected: Shift+F2 works on the item under the cursor only (batch rename is a later feature).
   - No warning dialog: Esc changes nothing, Ctrl+Z brings the old extension back. Status line "Renamed “a.txt” to
     “a.md”" as any rename.

## Acceptance criteria
1. Item 1: the cause is named in the report; the quit test passes on Windows, Linux and macOS (exit code 0), with and
   without a running copy (the question, both answers); `state.json` is whole after each.
2. Item 2: tests for the name rule (".txt" kept, changed, deleted → no extension; refused names; nothing on disk
   before Enter and after Esc; a typed taken name keeps the editor open; a hidden name), the template lookup
   (a fake template folder on Linux, a registry entry read on Windows if possible, empty fallback), "(2)", Esc, Ctrl+Z.
3. Item 3: tests for Shift+F2 and the slow click on the extension (what is selected, "tar.gz", ".gitignore"; a file
   without extension; a folder; Esc; Ctrl+Z; a case-only change on Windows and macOS); a probe scene in the real window.
4. The old submenu and its texts are gone; `duo_uk.ts` has 0 unfinished; `tst_texts` passes.
5. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP". Read the logs
   before handing in the report.
6. `reports/034.md` with "New and changed texts".

## Manual checks for the author
1. Close DUO a few times (with the cross, Alt+F4; during a big copy it asks, both buttons work): no error window, and the tabs come back at the
   next start.
2. Shift+F7, type "test.docx", Enter: Word opens it without an error. Shift+F7, type "нотатки", Enter: "нотатки.txt". Shift+F7, delete ".txt", Enter: a file with no extension.
3. Shift+F2 on "a.txt", type "md", Enter: "a.md"; a slow click on "txt" in the Ext column does the same.

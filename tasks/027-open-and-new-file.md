# 027: Open files in their program, and "New file"

Status: done (PR #88, accepted 2026-12-10)
Roadmap item: C6 "New (folder, txt)"; opening files (Platform layer "open with the default program", SPEC section 4).
Depends on: 026 (PR #85).
Branch: `task/027-open-and-new-file`, new pull request.

## Goal
1. Enter or a double-click on a file opens it in the program the system uses for it. Today nothing happens:
   `DefaultAppLauncher` is still a stub (`not_implemented_stubs.h`).
2. Create a new text file, Markdown file or file with any name in the current folder, at once, with its name
   ready to type, like "Нова папка" (task 022).

## Context (author's feature inventory, quoted)
- "Нова папка чи файл створюється одразу з ім'ям у режимі редагування, без діалогу, у поточній папці. … Після
  створення файл виділений, Enter відкриває його."
- "«Новий файл ▾» відкриває плоский список … («Текстовий файл» угорі, далі інші типи й шаблони, «Інший файл…»
  дає довільну назву й розширення)."
- "Без вікон і питань: об'єкт створюється відразу з вільною назвою («Нова папка», «Нова папка (2)») і лишається
  в режимі перейменування в самому списку (Enter зберігає назву, Esc лишає типову, нічого не втрачається;
  Ctrl+Z прибирає створений об'єкт)."
- "Безпека лишається: створення через тимчасовий файл і перейменування, без перезапису; якщо назва зайнята,
  додаємо «(2)»; створений документ лише виділяється, а не відкривається (Enter відкриє): нічого не запускаємо
  без відома."
- Platform layer: "«відкрити програмою за замовчуванням»" is one of its interfaces, one implementation per OS.

## Scope
1. **Open (Enter, double-click, the middle-button double-click of 013-fix-1)** on a file: `DefaultAppLauncher`
   for each OS (Windows: `ShellExecuteW` "open"; macOS: `open`; Linux: `xdg-open`, or an equivalent behind the
   same interface). Core stays Qt Core only; if the simplest correct way is `QDesktopServices` (Qt Gui), the
   implementation lives in App and is given to Core through the interface: say which one you chose and why.
   Several selected files and Enter: each of them opens (at most 10 at once; more: the status bar asks nothing,
   it says "Відкрито 10 з 25: більше 10 за раз не відкриваю" — wording may be improved, the reason must stay).
   Folders keep opening in the pane, as now.
2. **When opening fails**, the status bar says why in one line, for example "Не відкрито «звіт.xyz»: немає
   програми для файлів .xyz" or "Не відкрито «x»: файла вже немає". Never a silent nothing.
3. **New file** in the main Menu, next to "Нова папка": a submenu "Новий файл" with "Текстовий файл" (.txt),
   "Markdown" (.md) and "Інший файл…". **Shift+F4** creates a text file (classic file manager key, physical
   key). Names: "Новий текстовий файл.txt", "Новий файл.md"; "Інший файл…" creates "Новий файл" with no
   extension. Taken name: "(2)", "(3)" before the extension. The file is empty (0 bytes), created through a
   temporary name and a rename without overwrite, as the inventory says.
4. The new file is selected and its name is in the rename editor of 022, with the part **before the
   extension** selected. Enter keeps the typed name, Esc keeps the first one. One Ctrl+Z step removes it (to
   the Trash, as 025 does for copies), even after the first rename.
5. In a folder where creating is not possible (read-only, vanished): the reason in the status bar, as for a
   new folder in 022.
6. Small fix seen in 026: when DUO starts, the keyboard focus is not in the list of the active pane (Ctrl+A does
   nothing until a click). Put it there at start.

## Out of scope
"Новий файл ▾" button on an action bar (there is no action bar yet); Office and OpenDocument types and own
templates; "Відкрити за допомогою…"; Enter on ZIP; context menu; F3 / F4 viewer and editor (C9).

## Acceptance criteria
1. Tests (Core): names "Новий текстовий файл.txt", "(2)", "(3)"; empty file; no overwrite when the name appears
   between the check and the rename; read-only folder gives the reason; Ctrl+Z after create and after
   create + rename.
2. Tests: the launcher is called with the right paths for Enter, double-click and several files; the limit of
   10; each failure text. The real launcher is not called in CI (a fake one is injected); say so in the report.
3. Probe in the real window: Shift+F4, typing a name, Enter; Esc; the Menu items; screenshots in
   `docs/screenshots/027/`.
4. On Windows for real: Enter on a .txt opens Notepad (or the user's program), on a .pdf its program; an
   unknown extension gives the line of point 2 (or the system's "open with" window, if Windows shows one:
   report which).
5. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   Read the CI logs before handing in the report (`docs/WORKFLOW.md`).
6. `reports/027.md`.

## Manual checks for the author
1. Enter on a photo and on a text file: they open in your programs.
2. Shift+F4, type "нотатки", Enter: "нотатки.txt" appears; Enter opens it.
3. Ctrl+Z: the file goes to the Recycle Bin.

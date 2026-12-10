# 026: Clipboard for files, and "Copy as…" (name, path)

Status: done (PR #85, accepted 2026-12-10)
Roadmap item: C6 "Copy as…", clipboard.
Depends on: 025 (PR #82, merged).
Branch: `task/026-clipboard`, new pull request.

## Goal
Copy, cut and paste files with Ctrl+C / Ctrl+X / Ctrl+V, inside DUO and together with the system file
manager (Explorer, Finder, Linux file managers), and copy names and paths as text.

## Context (author's feature inventory, section 5, quoted)
"Підменю «Копіювати як…» у контекстному меню й у ☰ Меню: «Ім'я», «Повний шлях», «Шлях у лапках» (для
командного рядка), «Адреса (URL)» (лише для хмарних і серверних місць). Ctrl+Shift+C копіює повний шлях.
Кілька об'єктів: кожен з нового рядка. Формат шляху відповідає поточній ОС. Після копіювання на секунду
з'являється «Скопійовано»."

Author decisions (2026-12-10): Ctrl+X moves nothing until Ctrl+V (as in Explorer); paste of images or text
from the clipboard as new files: later; "New text file": a later small task.

## Scope
1. **Ctrl+C** puts the selected items (or the focused one, rule of 023) on the system clipboard as files, in
   the formats the system file manager reads: `text/uri-list` / `QMimeData::setUrls` on all systems, plus on
   Windows `Preferred DropEffect` (DROPEFFECT_COPY = 1, DROPEFFECT_MOVE = 2) and on Linux
   `x-special/gnome-copied-files` (`copy`/`cut` + URLs) and KDE `application/x-kde-cutselection`. macOS: URLs.
   OS-specific formats go behind the Platform layer.
2. **Ctrl+X** does the same and marks the items as cut: they are drawn faded (about 50 % opacity) in both
   views until they are pasted, the clipboard changes, or Esc in that pane. Nothing moves yet.
3. **Ctrl+V** in a pane reads the clipboard (from DUO or from another program): a copy, or a move when the
   data says "cut". It starts an ordinary queue task into the pane's current folder: the same conflict card,
   status bar line and Ctrl+Z step as F5 / F6. After a cut-paste the clipboard is cleared (as Explorer does).
   Paste into the folder the items come from: copy beside with "(2)" (the box of 024 for one item; several
   items get "(2)" without asking); a cut-paste into the same folder does nothing and says so ("Не переміщено:
   файли вже в цій папці").
4. Clipboard without files: Ctrl+V does nothing and the status bar says "У буфері обміну немає файлів".
5. **"Копіювати як…"** submenu in the main Menu: "Ім'я", "Повний шлях", "Шлях у лапках". Text, one item per
   line, native separators (`QDir::toNativeSeparators`). **Ctrl+Shift+C** = full path. Status bar: "Скопійовано
   шлях: C:\…" (one item) / "Скопійовано шляхи: 3" (several), as an ordinary info line.
   "Адреса (URL)" is for cloud/server places: not now (no such places yet).
6. Keys by physical key (Ukrainian layout). In text fields (rename, address, name box) Ctrl+C/X/V stay the
   field's own.
7. Menu items show their keys; Ctrl+V is disabled with the tooltip "У буфері обміну немає файлів" when there
   are none.

## Out of scope
Pasting images or text as files; context menu (later task); "Адреса (URL)"; drag and drop (C7).

## Acceptance criteria
1. Tests (Core / Platform): the MIME data written for copy and for cut on each OS; reading back copy/cut
   from data made like Explorer, GNOME Files, Dolphin and Finder make it; paste into the same folder; cut
   cleared after paste; "Копіювати як" texts with native separators and quotes, several items.
2. Tests (window): cut items faded and back to normal after paste / Esc / clipboard change.
3. Probe in the real window: Ctrl+C, Ctrl+V into the other pane; Ctrl+X, Ctrl+V; Ctrl+Shift+C; the status bar
   lines; screenshots in `docs/screenshots/026/`.
4. Report says which interop was tried for real (on Windows: copy in Explorer → paste in DUO, and back) and
   which only by tests.
5. CI green on Windows, Linux and macOS: 0 "error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP"
   (CI machines may have no clipboard: skip only with that reason).
6. `reports/026.md`.

## Manual checks for the author
1. Copy two files in Explorer (Ctrl+C), paste in DUO (Ctrl+V); then copy in DUO and paste in Explorer.
2. Ctrl+X on a file in DUO: it turns pale; Ctrl+V in the other pane: it moves; Ctrl+Z brings it back.
3. Ctrl+Shift+C on a file, paste in Notepad: the full path.

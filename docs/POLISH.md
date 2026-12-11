# Small fixes waiting for a batch

Author's rule (2026-12-10): small fixes are not given to the worker one by one. The manager collects them here and
puts them into one task when there are enough of them (about 5-10), or adds them to the next bigger task that
touches the same place.

## Waiting
- Paste of 100,000 files copied in another program (Ctrl+V): after 031, 176 ms to the status bar line (target 200 met),
  gap 75 ms (target 50 not met). The time is the reading of 100,000 names and the queue task on the window's thread
  (report 031). A drop of the same files meets both targets (131 / 38 ms); its drag coming in takes 77 ms.
- Gaps of 170-222 ms while a paste of a cut or a Retry works (report 029, cause not looked for).
- `resize-probe` knows only the main monitor; it should take the laptop's built-in screen (WORKFLOW rule).
- Status bar and panel rows: no bold verbs ("Копіювання", "Скасовано:", "Скопійовано"… all regular weight). A task that waits
  for a decision: the verb **and its description** ("Копіювання з «Звідки (9)» у «Куди» · 5 файлів") in the orange accent;
  bytes and % stay grey. Mockup: `docs/design/mockups/status-no-bold.html` (author, 2026-12-10).
- README picture (`docs/screenshots/016/1-few-tabs-both-panes.png`) is Ukrainian and old: replace it with a current one,
  English UI, dark theme, both panes with a few tabs and real-looking folders, at the laptop's built-in screen size.
- CI time on Windows near the 20-minute limit (report 032).
- **Human texts in the status bar** (author, 2026-12-11; full list approved, now task 033 item 8): a colon instead of the dot between the places and the objects:
  "Копіювання з «Відео» у «Архів»: 4 папки, 24 файли". Go through all lines of the status bar and the panel for more of
  this kind. Also a grammar slip seen: "1 папка · чекає: ці папки вже в роботі" (plural for one folder); a waiting task
  should say what it waits for, for example "чекає, поки закінчиться копіювання в «Архів»".
  Second example (author): "Не скасовано: створити папку «Рахунки» · у папці вже є файли" → one sentence, the colon
  before the reason, not after the verb: "Не вдалося скасувати створення папки «Рахунки»: у ній уже є файли".
  Rule of thumb: the line reads as one plain sentence; a colon introduces what/why, the dot separates only the link
  "Подробиці".
- **New file by its name** (author, 2026-12-11): replace the "Новий файл" submenu (.txt / .md / Інший файл…) with one
  command. **Shift+F7** (pairs with F7 = new folder; shown in the Menu) and **Shift+F4** (kept for Total Commander
  users) open the name editor right in the pane; the typed extension decides the type ("звіт.md", "список.csv").
  The editor starts with "Новий файл.txt" (".txt" visible, the part before it selected); the name is taken exactly as typed, so deleting ".txt" gives a file with no extension (author). If the system has a template for that extension (Windows
  "ShellNew" of the Explorer "New" menu, e.g. .docx/.xlsx; Linux XDG Templates folder), the file is made from it so
  it opens without a "damaged file" error; otherwise empty. Template lookup goes behind the Platform layer. Taken
  name → "(2)" as now; Esc creates nothing; one Ctrl+Z step removes it (as in 027).

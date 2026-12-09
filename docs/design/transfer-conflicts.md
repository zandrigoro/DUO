# Transfer conflicts: how DUO decides and asks

Status: approved by the author (2026-12-08); revised 2026-12-09. **Texts and layout: superseded by the approved mockup `docs/design/mockups/transfer-panel.dc.html` and task 021** (buttons are verbs: Пропустити / Замінити / Зберегти обидва / Замінити лише старіші / Окремою папкою). Behaviour below still holds; after the "photographer" walk-through (sections 2, 3, 4, 7, 8). Replaces the conflict cards of task 020 and fixes 3–8.

## Principles
1. **Ask at most once per task**, before anything is overwritten. Never ask about something that loses nothing.
2. **Name the outcome, not the mechanism.** Buttons say which version stays: "Нові", "Наявні", "Обидві". They do not say "Замінити / Пропустити", which describe a direction and are easy to read the wrong way round.
3. **No highlighted default.** A conflict has no safe default. Windows 8's usability study dropped defaults for this reason: a default risked data loss. Enter does nothing on the card; Escape is "Скасувати завдання".
4. **Facts, not adjectives.** Show size and date in aligned columns, and put the newer and the larger value in bold. Do not use words like "новіший", which users misread as a place.
5. **Nothing is lost silently.** Every file that stays behind or gets a new name is counted in the result.
6. **Every button says what will come out, with numbers** ("20 мальв підуть у Кошик, у папці буде 50 маків").
7. **A wrong click can be undone.** Replaced files go to the Trash where the disk has one (section 8).

Research behind this:
- Windows 8 "file name collision" design: one bulk question ("Replace all / Skip all / Let me decide"), then two columns with a checkbox per version. No defaults, and the newer or larger value in bold.
- Windows 10/11 and Total Commander merge folders silently.
- GNOME Files and KDE Dolphin ask about the folder and then again per file; both projects have open complaints about it.
- macOS Finder's "Replace" deletes the existing folder.

## 1. Classify every object before asking (in the counting pass)
While the task counts (it already walks the sources), it also looks at the target path of every object. It reads names, sizes and dates only, never contents. Each object falls into one class:

| Class | What | What DUO does, without asking |
|---|---|---|
| New | nothing with that name in the target | copy / move |
| Same file | a file with the same name, **same size and same modification time** | copy: nothing to do (counted as "вже були"). Move: remove the source; it counts as moved (author's decision pending, see below) |
| Folder on folder | a folder with the same name | merge: go inside and classify its content |
| Type clash | a file where a folder is, or a folder where a file is | keep both: the incoming one gets " (2)" (counted as "перейменовано") |
| **Different file** | a file with the same name, different size or time | **the only case that asks** |

Name comparison uses the target disk's rules (case-insensitive on Windows and macOS by default, NFC). "Photo.JPG" onto "photo.jpg" is the same name on Windows.

## 2. What starts at once, and what waits
Objects outside any folder with a question are copied or moved while the question waits.
**A folder with at least one different file inside (at any depth) waits as a whole**: nothing goes into it
until the answer (author, 2026-12-09). So "Скасувати" leaves no trace there, and "Окремою папкою" is
still possible.

## 3. One question per task (only if there is at least one different file)
The card in the transfers panel. Each option is a button with its outcome written next to it, in
numbers. No button is highlighted; Enter does nothing; Escape cancels the task.

### 3.1 Different files inside a folder that already exists, and **no** same files there
(It looks like another set of files with the same names: the photographer copied poppies into
"Мальви/9.12.2026".)
```
Папка «9.12.2026» вже є в «Мальви».
[20 файлів] мають ті самі назви, але інший вміст. Ще [30 файлів] нові.
Що зробити?
  [Окремою папкою]        нові підуть у «9.12.2026 (2)», наявна папка не зміниться
  [Замінити 20]           20 наявних підуть у Кошик, у папці буде 50 нових
  [Залишити наявні 20]    20 наявних лишаться, додадуться 30 нових
  [Зберегти обидві]       20 нових збережуться як «назва (2)», разом 70
```
"Окремою папкою" puts the whole incoming folder next to the existing one as "name (2)".

### 3.2 Different files, and **also** same files in that folder
(It looks like the same set, updated: a weekly backup.)
```
У «Фото» [12 файлів] змінено, 5000 однакові, [40 файлів] нові.
  [Оновити до новіших]    12 старіших версій підуть у Кошик
  [Залишити наявні]       12 наявних лишаться, 40 нових додадуться
  [Зберегти обидві]       12 нових збережуться як «назва (2)»
```
"Оновити до новіших" keeps, per file, the later modification time (equal times are "same file", so it never
ties). If in some file the existing one is newer, the outcome text says so: "9 старіших версій підуть у
Кошик, 3 наявні новіші й лишаться".

### 3.3 Different files directly in the target folder (no merged folder)
As 3.2 if the task also has same files, otherwise the 3.1 options without "Окремою папкою".

### 3.4 Several folders with questions in one task
One card; the choice applies to all of them: "У 2 папках є файли з тими самими назвами…". The list
(section 4) is grouped by folder, and each folder can get its own choice there, also "Окремою папкою".

### 3.5 Exactly one different file
The card shows that file instead of a count:
```
«звіт.pdf» вже є в «Documents»
            Розмір     Змінено
Новий       1,2 МБ     08.12.2026 21:50      (bold: larger, newer)
Наявний     1,1 МБ     01.12.2026 10:00
Який залишити?   [Новий]   [Наявний]   [Обидва]
```

### 3.6 Links instead of names
"[20 файлів]" and "[30 файлів]" are links. "20 файлів" opens the list of section 4 (both versions, a
choice per file); it replaces the old "Вирішити для кожного…" link. "30 файлів" opens a plain list of the
new names. The card never lists names itself: they need not be numbers in order.

### 3.7 No Trash on the target disk
The outcome text says it plainly, with "назавжди" in bold: "Замінити 20: 20 наявних буде **видалено
назавжди**" (section 8).

## 4. The list behind "[20 файлів]": two check boxes per row
This is the Windows 8 detailed view, inside the panel. It opens from the count link on the card (3.6). It is a scrolling list, not a dialog. With several folders (3.4) it is grouped by folder, and each folder header has its own choice, "Окремою папкою" included:

```
                      Нові (з Downloads)          Наявні (в AZ)
[✓] [✓]  звіт.pdf      1,2 МБ  08.12 21:50   [ ]  1,1 МБ  01.12 10:00
...
[✓] усі нові   [ ] усі наявні                                   [Готово]
```
- **One check box per version.** Both ticked means keep both ("(2)"); one ticked means keep that one; none ticked means the existing one stays.
- **Defaults:** nothing ticked on either side. "Готово" stays off until every row has at least one tick. This follows Windows 8: no hidden default.
- The newer and the larger value are in bold. The full path is in the tooltip.

## 5. Moves
- A same-volume move of a folder whose name is free is one rename, with no walk.
- A same-volume move onto an existing folder merges, as in section 1. The source folder is removed when it is empty; on Windows the read-only attribute is cleared first (020-fix-7).
- **Same file** on a move: the source copy is removed (DECISIONS 2026-12-09).
- Everything that stays in the source is in "Подробиці" (section 7).

## 6. Not conflicts (they never ask)
- Into itself or into its own subfolder: refused before the start.
- Not enough space: refused before the start. With "Нові" the space that the replaced files free is taken into account.
- Copying into the same folder (F5 with the same folder on both sides): a status message, as now. A duplicate with " (2)" is "Copy as…", task 023.
- Errors (no access, locked, gone, read error): collected per object, the task goes on, "Повторити невдалі".
- The same task twice, or tasks that overlap: refused or queued, as in 020-fix-7.

## 7. Result line and "Подробиці" (author, 2026-12-09)
The line is short. The reasons are behind one link.
- All done: **"Скопійовано 250"** (a move: "Переміщено 250").
- Not all done: **"Скопійовано 137 з 250 · Подробиці"**. Red if anything failed.
- "Окремою папкою": "Скопійовано 50 у «9.12.2026 (2)»".
- Something replaced or saved as "(2)", all done: "Скопійовано 250 · Подробиці".
- Nothing done: **"Не скопійовано нічого · Подробиці"** (or the reason, if the task did not start:
  "Не скопійовано: не вистачає місця (потрібно 12 ГБ, вільно 3 ГБ)").
- Counted: files; an empty folder counts as one. A move on one disk that renames a whole folder counts
  the files inside if they are known, else 1.
- Never "0 з …", never "nothing changed" without a reason.

**"Подробиці"** opens a list grouped by reason; each group opens to its names. Every object the user
chose is in exactly one group (a bug otherwise: `Q_ASSERT` in debug, and a test over every group):
| Group | When |
|---|---|
| Скопійовано / Переміщено | new in the target (a move: also the same file that was already there; DECISIONS 2026-12-09) |
| Замінено (старі в Кошику / видалено назавжди) | the user chose the new versions |
| Збережено як «(2)» | "Зберегти обидві", or a file met a folder of the same name ("назва зайнята") |
| Уже були | same file, or a folder already there with nothing new for it |
| Уже на цьому місці | source and target are the same place |
| Ви залишили наявні | the user kept the existing ones (a move: they stay in the source) |
| Наявні новіші | "Оновити до новіших" and the existing one is newer |
| Пропущено: не звичайний файл | pipe, socket, device (Linux, macOS); never opened |
| Скасовано | not done because the user cancelled |
| Помилка | with the reason per file and "Повторити невдалі" |

If the line is wider than its place, it is cut with "…" and the whole line is in the tooltip.

## 8. Replaced files go to the Trash
A replaced existing file is moved to the Trash (Recycle Bin) of its disk before the new one takes its
name, through the Platform layer. Where the disk has no Trash (removable disks on Windows, network
shares, a disk without a writable trash folder), it is deleted, and the card says "назавжди" beforehand
(3.7). "Подробиці" says which of the two happened.

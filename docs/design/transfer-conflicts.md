# Transfer conflicts: how DUO decides and asks

Status: proposal by the manager (2026-12-08). Waiting for the author's approval. Replaces the conflict cards of task 020 and fixes 3–8.

## Principles
1. **Ask at most once per task**, before anything is overwritten. Never ask about something that loses nothing.
2. **Name the outcome, not the mechanism.** Buttons say which version stays: "Нові", "Наявні", "Обидві". They do not say "Замінити / Пропустити", which describe a direction and are easy to read the wrong way round.
3. **No highlighted default.** A conflict has no safe default. Windows 8's usability study dropped defaults for this reason: a default risked data loss. Enter does nothing on the card; Escape is "Скасувати завдання".
4. **Facts, not adjectives.** Show size and date in aligned columns, and put the newer and the larger value in bold. Do not use words like "новіший", which users misread as a place.
5. **Nothing is lost silently.** Every file that stays behind or gets a new name is counted in the result.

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

## 2. Copying and moving start at once
Objects that do not conflict are copied or moved while the question waits. Different files wait for the answer, and nothing is overwritten before it.

## 3. One question per task (only if there is at least one different file)
The card in the transfers panel:

```
У «AZ» вже є 140 файлів з такими самими назвами, але іншим вмістом.
Які версії залишити?
  [Нові]   [Наявні]   [Новіші з двох]   [Обидві]          Вирішити для кожного…
Ще 300 файлів однакові: їх не чіпаю. Папки з однаковими назвами об'єднуються (5).
```
- **Нові:** the incoming versions replace the existing ones. On Windows a read-only existing file is replaced too; that was decided in 020-fix-3.
- **Наявні:** the existing versions stay. On a copy the incoming ones are not copied. On a move they stay in the source, and so does their folder. The result says how many stayed.
- **Новіші з двох:** per file, the one with the later modification time stays. Equal times count as "same file" (section 1), so this never ties.
- **Обидві:** the incoming one is saved as "name (2).ext".
- **Вирішити для кожного…** opens the list (section 4).
- The grey last line is information only. It shows only the parts that apply.
- No check box "для всіх": the question already covers the whole task.
- **With exactly one different file**, the card shows that file instead of a count:
  ```
  «звіт.pdf» вже є в «Documents»
              Розмір     Змінено
  Новий       1,2 МБ     08.12.2026 21:50      (bold: larger, newer)
  Наявний     1,1 МБ     01.12.2026 10:00
  Який залишити?   [Новий]   [Наявний]   [Обидва]
  ```
  There is no "Новіший" button here: with one file, "Новий" or "Наявний" already says it.

## 4. "Вирішити для кожного…": one list, two check boxes per row
This is the Windows 8 detailed view, inside the panel. It is a scrolling list, not a dialog:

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
- **Same file** on a move (author's decision pending): recommended, the source copy is removed.
- Everything that stays in the source is listed in the result: "Переміщено 60 · залишилось у джерелі 7 (ви залишили наявні)".

## 6. Not conflicts (they never ask)
- Into itself or into its own subfolder: refused before the start.
- Not enough space: refused before the start. With "Нові" the space that the replaced files free is taken into account.
- Copying into the same folder (F5 with the same folder on both sides): a status message, as now. A duplicate with " (2)" is "Copy as…", task 023.
- Errors (no access, locked, gone, read error): collected per object, the task goes on, "Повторити невдалі".
- The same task twice, or tasks that overlap: refused or queued, as in 020-fix-7.

## 7. Result line (status-bar block and finished row)
Rule (author, 2026-12-09): **every object the user chose is explained by some part of the line.**
When DUO does not do what was asked, the line says why. It never shows "0" and never only
"nothing changed". Parts that do not apply are left out; parts are joined with " · ".
Every part names what it counts: файл(и/ів), папк(у/и/ок).

### 7.1 The task did not start (one line, nothing was written)
| What happened | Line |
|---|---|
| Not enough space | "Не вистачає місця: потрібно 12 ГБ, вільно 3 ГБ" |
| A folder into itself | "Папку не можна скопіювати саму в себе: …" |
| The target folder is gone | "Папки, куди копіювали, більше немає: …" |
| The same or an overlapping task is already running | "Чекає: ці папки вже в роботі" (queued, 020-fix-7) |

### 7.2 What happened to each object (parts of the line)
| # | What happened | Part of the line |
|---|---|---|
| 1 | Copied / moved, new in the target | "Скопійовано 12 файлів і 2 папки" / "Переміщено …" |
| 2 | Different file, the user chose the new version | counted in 1, plus "3 наявні замінено" |
| 3 | Same file (name, size, time) already there, copy | "5 файлів уже були" |
| 4 | Same file already there, move | counted as moved in 1 (the source copy is removed; DECISIONS 2026-12-09) |
| 5 | Folder already there and nothing new went into it | "1 папка вже була" (only then; a folder that received something is explained by its files) |
| 6 | Source and target are the same place (same folder, or another path to it) | "1 папка вже на цьому місці" / "5 файлів уже на цьому місці" |
| 7 | Different file, the user kept the existing one, copy | "3 не скопійовано: ви залишили наявні" |
| 8 | The same, move | "3 залишилось у джерелі: ви залишили наявні" |
| 9 | "Новіші з двох", the existing one is newer, copy | "3 не скопійовано: наявні новіші" |
| 10 | The same, move | "3 залишилось у джерелі: наявні новіші" |
| 11 | "Обидві" | "3 збережено як «(2)»" |
| 12 | A file meets a folder of the same name, or the reverse | "1 збережено як «(2)»: назва зайнята" |
| 13 | Not a regular file (pipe, socket, device; Linux and macOS) | "1 пропущено: це не звичайний файл" (never opened) |
| 14 | Failed | "Не вдалося: 2 файли"; the panel lists each one with its reason |
| 15 | Cancelled by the user | "Скасовано: скопійовано 6 з 67 файлів" plus the parts above; with nothing done "Скасовано: нічого не скопійовано" |

A link is counted as a file. A move on one disk that renames a whole folder counts 1 folder.
Examples: "Скопійовано 231 файл · 300 файлів уже були"; "Переміщено 60 файлів · 7 залишилось у
джерелі: ви залишили наявні"; "1 папка вже була".

If no part applies, that is a bug: `Q_ASSERT` in debug builds and a test over every row.


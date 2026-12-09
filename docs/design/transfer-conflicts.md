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
Rules (author, 2026-12-09):
- **Every object the user chose is explained.** When DUO does not do what was asked, the line says
  why. Never "0", never only "nothing changed".
- **One pattern, no mixture.** The line has at most two parts, always in this order, joined with " · ":
  1. **"Скопійовано N …"** (a move: **"Переміщено N …"**): what was done.
     After a colon, only the cases the user should know about: "3 замість наявних", "2 як «(2)»".
  2. **"Не скопійовано N …: <reasons>"** (a move: **"Не переміщено N …: <reasons>"**): what was not done,
     with a short reason for each group, in the fixed order of the table below.
  A part that would be empty is left out. Counts name what they count: файл(и/ів), папк(у/и/ок);
  the reasons use bare numbers when there is more than one reason.
- A failure is a reason of part 2 ("помилка"); then the line is red and the panel lists each object
  with its own reason.

### 7.1 The task did not start (nothing was written)
| What happened | Line |
|---|---|
| Not enough space | "Не скопійовано: не вистачає місця (потрібно 12 ГБ, вільно 3 ГБ)" |
| A folder into itself | "Не скопійовано: папку не можна скопіювати саму в себе" |
| The target folder is gone | "Не скопійовано: папки, куди копіювали, більше немає" |
| The same or an overlapping task is running | not a result: the row waits, "Чекає: ці папки вже в роботі" (020-fix-7) |

### 7.2 Part 1, "Скопійовано" / "Переміщено"
| # | What happened | How it shows |
|---|---|---|
| 1 | New in the target | counted: "Скопійовано 12 файлів і 2 папки" |
| 2 | Different file, the user chose the new one (or "Новіші з двох" and the new one is newer) | counted, and after the colon "3 замість наявних" |
| 3 | "Обидві" | counted, and after the colon "2 як «(2)»" |
| 4 | A file meets a folder of the same name, or the reverse | counted, and after the colon "1 як «(2)», бо назва зайнята" |
| 5 | Move: the same file was already in the target | counted as moved (the source copy is removed; DECISIONS 2026-12-09) |

A link counts as a file. A move on one disk that renames a whole folder counts 1 folder.

### 7.3 Part 2, "Не скопійовано" / "Не переміщено" (reasons in this order)
| # | What happened | Reason |
|---|---|---|
| 6 | Same file (name, size, time) already there (copy) | "уже були" |
| 7 | Folder already there and nothing new went into it | "уже були" (counted as a folder; a folder that received something is not mentioned) |
| 8 | Source and target are the same place | "уже на цьому місці" |
| 9 | Different file, the user kept the existing one | "ви залишили наявні" |
| 10 | "Новіші з двох", the existing one is newer | "наявні новіші" |
| 11 | Not a regular file (pipe, socket, device; Linux and macOS), never opened | "це не звичайний файл" |
| 12 | Cancelled by the user: everything not done yet | "ви скасували" |
| 13 | Failed | "помилка" (red line; the panel lists each object and its reason) |

A move that does not move a file leaves it in the source; the line does not repeat that.

### 7.4 Examples
- "Скопійовано 1 папку"
- "Не скопійовано 1 папку: уже була"
- "Скопійовано 231 файл · Не скопійовано 300 файлів: уже були"
- "Скопійовано 15 файлів: 3 замість наявних, 2 як «(2)»"
- "Переміщено 60 файлів · Не переміщено 7 файлів: ви залишили наявні"
- "Скопійовано 12 файлів · Не скопійовано 9 файлів: 5 уже були, 3 наявні новіші, 1 помилка"
- "Скопійовано 6 файлів · Не скопійовано 61 файл: ви скасували"
- "Не скопійовано 5 файлів: уже на цьому місці"

If no part applies, that is a bug: `Q_ASSERT` in debug builds and a test over every row.
If the line is wider than its place, it is cut with "…" and the whole line is in the tooltip.


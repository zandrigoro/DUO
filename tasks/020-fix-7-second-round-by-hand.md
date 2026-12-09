# 020-fix-7: the author's second round by hand

Status: done (PR #55; CI was red, fixed in fix-8)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Why
020-fix-6 is good: CI is green on Windows, Linux and macOS (head 43f1021). Then the author tried it on Windows 11 again (2026-12-08). He found six problems; the screenshots are in his message. On his PC the user folders and their copies carry the Windows **read-only attribute on folders** (R--- in the Attributes column). This is common on Windows: Explorer sets it on folders that have a custom view or icon. It is behind problem 3.

## Problem 1: Merge for all still asks about every file inside
Folder "1" (50 files) is copied A → B. Then it is copied again. The card asks about folder "1"; the author ticks "Для всіх у цьому завданні" and clicks "Об'єднати". A new question then comes for the first file inside, and so on. He had already said what to do with the folder, so this question is a surprise.

**Required (author, 2026-12-08): ask about the folder, and that one answer covers everything inside.**
The author does not want folders merged silently: the user may not know that the target already has such a folder. He also does not want a second round of questions about the files.

The folder card asks **one** question:
```
Папка «Фото» вже є в цільовій папці · однакових файлів усередині: 12
Нова:    папка   08.12.2026 21:50
Наявна:  папка   26.11.2026 14:30
Однакові файли: [Залишити новіші ▾]
[ ] Для всіх у цьому завданні   [Об'єднати]  [Зберегти обидві]  [Інше ім'я…]  [Пропустити]
```
- **The count of same-name files.** It walks both trees by name only (no content), with the same counting as the totals. While it counts, the card says "рахую…", and the buttons work at once. If there are 0, the "Однакові файли" line is hidden.
- **"Однакові файли"** is a drop-down with:
  - Залишити новіші (default);
  - Замінити;
  - Пропустити;
  - Зберегти обидва;
  - Питати про кожен.

  It sets what Merge does with every same-name file inside this folder, nested folders included.
- **"Об'єднати"** is primary: one click merges the whole folder with the chosen file rule, and **no further question** about files comes from that folder.
- **"Для всіх у цьому завданні"** also covers the other folder conflicts of the task, with the same file rule.
- **A file-and-folder conflict inside** (a file where a folder is, or the reverse) still asks; it has no safe default.
- **"Зберегти обидві", "Інше ім'я…" and "Пропустити"** work on the whole folder, as now.
- **There is no "replace the whole folder"** (deleting what is only in the existing folder). macOS Finder's Replace does that, and it loses data. Delete is task 021.
- Tests:
  - the author's case: folder "1" (50 files, some nested) copied twice. The second time there is exactly **one** answer (Merge, Keep the newer, for all) and no other question.
  - The count on the card is right, nested included.
  - Merge + "Питати про кожен" asks per file, as today.
  - A file-and-folder conflict inside still asks.

## Problem 2: F5 pressed 8 times starts 8 identical copies
The author pressed F5 eight times on the same selection and got eight copy tasks of the same 371 files into the same folder. They ran over each other: dozens of "Не вдалося замінити наявний файл (Access is denied.)" failures, because one task held a file that another task was replacing.

**Required:**
1. A new task identical to one that is **not finished** is not added: same kind, same sources, same target. This includes queued, running, paused and waiting for a decision. The status bar says, for 3 s: "Це копіювання вже в черзі" (or "Це переміщення вже в черзі").
2. Two tasks whose **targets overlap** (the same folder, or one inside the other) never run at the same time, and neither do tasks where one's source is the other's target. The later one waits as `Queued`. This replaces the "answered task goes on at once" deviation of task 020 for overlapping tasks only. Tasks that do not overlap still behave as now.
3. Tests for both, with the 8-times case.

## Problem 3: a move leaves the source folder and says "Скопійовано, але оригінал не вдалося видалити"
The author moved folder "01" from Downloads to AZ on the same drive. AZ already had "01", so he chose Merge. The result:
```
Переміщено 21 з 21 об'єкта · Downloads → AZ
Не вдалося: 1 об'єкт
C:\Users\AZ\Downloads\01 — Скопійовано, але оригінал не вдалося видалити (Access is denied.)
```
The empty "01" stayed in Downloads.

**Likely cause (check it):** "01" has the read-only attribute. On Windows, `RemoveDirectory` refuses a read-only folder ("Access is denied"). The files inside moved fine.

**Required:**
1. When a move removes a source folder that is now empty, or a source file, DUO clears the source's **read-only attribute** first, on Windows. The user asked to move it, so the original must go. Same pattern as the Replace fix in 020-fix-3: if the remove still fails, the attribute is put back and the failure is recorded.
2. The reason text must match what happened. For a move on one volume nothing was "copied". Use "Переміщено, але папку-джерело не вдалося видалити (…)" for a folder, and "…файл-джерело…" for a file. "Скопійовано, але оригінал не вдалося видалити" stays only for a cross-volume move, where a copy really happened.
3. Check other Windows remove and rename paths for the same read-only refusal. A same-volume rename of a read-only folder works on Windows, but test it. Fix what refuses.
4. Tests (Windows):
   - a same-volume move with Merge of a read-only folder: the source is gone, no failure;
   - a cross-volume move (fake volume) of a read-only folder and of a read-only file: the sources are gone;
   - a folder held open (another `QFile` inside it, or a current directory) still gives a collected failure with the right text.

## Problem 4: "Прибрати" on the last row leaves an empty panel saying "Немає передач"
**Required:** when the list becomes empty, the panel hides itself, whoever opened it. The "Немає передач" label goes away; nothing shows an empty panel.

## Problem 5: no "Прибрати" button
The author asks why the button exists. A failed task stays in the list so the user sees it. Once he has seen it, hiding the panel is the natural "OK".

**Required:**
- Remove the "Прибрати" button.
- When the user hides the panel (⌄, Escape, or a click on the block), every finished task in it that needed attention counts as seen and leaves the list. That means a failed task, one with failed objects, or one cancelled after publishing. "Повторити невдалі" / "Повторити" are there until then.
- The block's "Передачі: щось не вдалося" goes away when nothing unseen is left.
- `TransferQueue::remove` can stay as the call behind this.

## Problem 6: no "Сховати причини" button
The reasons are open by default (020-fix-3), and nobody needs to fold them.

**Required:**
- Remove the toggle. "Не вдалося: N об'єктів" is followed by the reasons box, always shown, up to 5 lines, then it scrolls. "Повторити невдалі" stays on the "Не вдалося" line.

## Also
- With several tasks, the card that waits for a decision was at the bottom, cut by the window (second screenshot). After problem 2 this should be rare, but the rule of 020-fix-3 still holds: the waiting card is always wholly in view. Check it again with 3+ tasks.

## Acceptance criteria
1. Problems 1–6 fixed as described, each with a test or a probe check (PASS lines as in fix-5 and fix-6).
2. Screenshots, light and dark, 780×560 and wide:
   - `14-folder-card-with-file-rule` (the folder card with the count and "Однакові файли");
   - `15-already-queued` (the status message);
   - `16-failed-no-buttons` (a failed row without "Прибрати" and "Сховати причини").
   Older screenshots that no longer match are taken again.
3. Strings in `duo_uk.ts` with plural forms; 0 unfinished; unused entries removed.
4. resize-probe and startup-probe: no worse than in fix-6.
5. CI green on Windows, Linux and macOS: 0 "not ok", 0 warnings, no new SKIP. Windows-only tests skip elsewhere with a true reason.
6. A section "020-fix-7" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the probes and the PR checks, reading each job log.

## Manual checks for the author (after this fix)
1. Copy a folder with many files twice (F5). The second time: one question about the folder, with the number of same-name files. Leave "Залишити новіші", click "Об'єднати". Expected: no more questions.
2. Press F5 several times quickly. Expected: one task; the status bar says it is already in the queue.
3. Move a folder (F6) onto a folder of the same name in the other pane, with Merge. Expected: the source folder is gone, no error.
4. Cause a failure, look at it, hide the panel with ⌄. Expected: the failed task is gone, and the status bar is calm again.

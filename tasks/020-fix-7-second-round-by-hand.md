# 020-fix-7: the author's second round by hand

Status: open
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Why
020-fix-6 is good: CI is green on Windows, Linux and macOS (head 43f1021). Then the author tried it on Windows 11 again (2026-12-08). He found six problems; the screenshots are in his message. On his PC the user folders and their copies carry the Windows **read-only attribute on folders** (R--- in the Attributes column). This is common on Windows: Explorer sets it on folders that have a custom view or icon. It is behind problem 3.

## Problem 1: Merge for all still asks about every file inside
Folder "1" (50 files) is copied A → B. Then it is copied again. The card asks about folder "1"; the author ticks "Для всіх у цьому завданні" and clicks "Об'єднати". A new question then comes for the first file inside, and so on. He had already said what to do with the folder, so this question is a surprise.

**Required (author, 2026-12-08: "one question, not two"):** folders are **merged without a question**, as Explorer and Total Commander do. Only real file conflicts ask.
- Folder on folder: no card. The content goes into the existing folder.
- The first same-name **file** inside asks with the file card. A small grey line on the card gives the context: "у папці «1», що об'єднується". "Для всіх у цьому завданні" then covers every later file conflict, so one answer is enough for the whole folder.
- When there is no same-name file at all, the copy finishes with **no question**.
- A file-and-folder conflict (a file where a folder is, or the reverse) still asks; it has no safe default.
- The folder choices "Зберегти обидва" and "Інше ім'я…" for a whole folder are dropped from the conflict flow. To copy a folder next to an existing one under another name, the user will use "Copy as…" (task 023). Remove `ConflictKind::FolderOnFolder` from the UI; Core may keep it for later.
- Tests:
  - the author's case: copy folder "1" (50 files, some nested) twice. The second time there is exactly **one** question. The answer is Keep the newer, for all, and no other question follows.
  - Two folders with no same-name files merge with **no** question.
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
   - `14-file-card-in-merge` (the one file card, with "у папці «1», що об'єднується");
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
1. Copy a folder with many files twice (F5). The second time: no question about the folder; one question about a file. Tick "Для всіх" and choose "Залишити новіший". Expected: no more questions.
2. Press F5 several times quickly. Expected: one task; the status bar says it is already in the queue.
3. Move a folder (F6) onto a folder of the same name in the other pane. Expected: the source folder is gone, no error.
4. Cause a failure, look at it, hide the panel with ⌄. Expected: the failed task is gone, and the status bar is calm again.

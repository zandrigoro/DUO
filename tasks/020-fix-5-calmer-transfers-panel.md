# 020-fix-5: a calmer transfers panel

Status: done (PR #55, CI green on 3 OS at c51b0f9)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request. Do it after 020-fix-4, in the same session.

## Why
On 2026-12-08 the author tried the panel by hand on Windows 11 (dark theme, wide window).

- **A decision costs extra clicks.** He copies, sees "Потрібне рішення" in the status bar, clicks it, and only then sees the question.
- **The panel stays open.** He answered with "Для всіх у цьому завданні" + "Пропустити". The task ended, but the panel stayed until he closed it by hand.
- **Old tasks get in the way.** He copied folder C from A to B, then copied it back. The panel showed the earlier, finished copy above the current question, and he could not tell what was being asked ("навіщо мені бачити попередню дію?").
- **The buttons are scattered.** On a wide window they sit in three places:
  - "Скасувати все / Очистити / Сховати" at the top right;
  - "Скасувати / Показати" at the far right of each row;
  - the choices at the bottom left.

  "Очі розбігаються."

The manager proposed the changes below in the thread. The author did not object.

## Scope

### 1. A decision opens the panel by itself
- When a task enters `DecisionNeeded`, the panel opens (if closed) and the decision card is scrolled into view.
- The panel does **not** take keyboard focus: the user may be typing in a pane. It stays non-modal.
- If the user hides the panel while a decision waits, it does not reopen for **that same** decision. A new decision (another object or task) opens it again. The status-bar block still says "Потрібне рішення" and opens it on click.

### 2. The panel closes by itself
- If the panel was opened **by the program** (point 1, or the block click while a decision waited), it hides itself as soon as nothing in it needs attention. That means no decision is waiting and no task failed or has failed files.
- If the user opened it himself (a click on the block with nothing waiting), it stays until he hides it.

### 3. Successful tasks leave the list
- A task that ends `Done` with **no failures** leaves the list as soon as it ends. This includes a task where every object was skipped.
- Instead, the status-bar block shows a short, calm (not coloured) result. It stays until the user **does something next** (author's decision). It does not vanish after a few seconds: a long copy often ends while the user looks elsewhere. The exact rule:
  - It hides on the first **click or key press in the DUO window** (any pane, menu, button, the block itself) that comes **at least 1.5 s after** the result appeared. Without that delay, someone typing while the copy ends would never see it.
  - Moving the mouse, scrolling and the window only gaining focus do **not** count. While DUO is in the background, the result waits.
  - The click or key that hides it still does its normal job: it is not swallowed.
  - A new transfer replaces it at once.
  - Implement this with one application-level event filter that is installed only while a result is shown and removed when it hides, so it costs nothing the rest of the time.
  - Examples: "Скопійовано: 371 файл", "Переміщено: 1 папка", "Пропущено: 371 файл" (when nothing was copied because all were skipped), or "Скопійовано: 12 файлів, пропущено: 3".
- A task that is cancelled with some objects published, failed, did not start, or has failed files stays in the list until the user removes it. Each such row gets a small "Прибрати" button.
- The queue in Core may keep finished tasks as now (Ctrl+Z, task 022, will need them). Only the **list** stops showing successful ones.
- "Очистити" goes away: nothing is left for it to do.

### 4. One place for the buttons
- **Header:** the title "Передачі" and, at the right, one painted × "Сховати" (tooltip "Сховати"; no font glyph). "Скасувати все" shows only while **two or more** tasks are active, next to the title.
- **Task row:** the row's own buttons (Пауза/Продовжити, Скасувати, Вгору, Повторити, Прибрати, Показати) form one group on the **left, directly under the row's text**, not at the far right of the window. The text and bar of a row are limited to a comfortable width (for example 720 px), so nothing in a row is far from the rest on a wide window.
- **Decision card:** one block with a light frame.
  - First line, in bold: "«02» вже є в цільовій папці".
  - Then two short lines, "Нове: …" and "Наявне: …"; the larger and the newer stay in bold.
  - Then one line: the "Для всіх у цьому завданні" check box, then the choices.
  - The **main choice is first and looks primary** (the default button style): "Об'єднати" for folder on folder, "Замінити" for file on file, "Зберегти обидва" for file and folder.
  - "Пропустити" is last.
  - The check box stays unchecked by default.
- Keyboard: Enter on the card means the main choice and Escape means "Пропустити". This works only when the card has focus, after the user clicks or Tabs into it. Point 1 does not give it focus.

## Out of scope
Any change to the engine, the conflict rules or the texts of choices, other than the ones above.

## Acceptance criteria
1. Points 1–4 work as described. Each is checked by the probe in the real app (the way 020-fix-3 checked "in view"). For each case the probe log says what it checked:
   - panel opened by a decision;
   - not reopened for the same decision after Hide;
   - closed by itself after the answer;
   - stays when opened by the user;
   - a successful task gone from the list, and the result stays in the block; it is not hidden by input in the first 1.5 s or while DUO is in the background; the next click or key hides it and still does its job;
   - a failed task stays and can be removed.
2. Screenshots, light and dark, at 780×560 and at a wide window (for example 1900 px), in `docs/screenshots/020/`:
   - `8-decision-opened` (the author's case: an earlier copy finished, now the copy back asks about folder "02"; only the current task is shown);
   - `9-result-in-block`;
   - `10-failed-stays`.
   Older screenshots that no longer match are taken again.
3. New and changed strings in `duo_uk.ts` with plural forms; 0 unfinished.
4. resize-probe and startup-probe as in the 020 report: no worse than before.
5. CI green on Windows, Linux and macOS: 0 "not ok", 0 warnings, no new SKIP.
6. A section "020-fix-5" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the probes and the PR checks, reading each job log.

## Manual checks for the author (after this fix)
1. Copy folder C from A to B with F5. Expected: no panel appears, and the block shows "Скопійовано: …" until your next click or key press in DUO.
2. Copy C back from B to A. Expected: the panel opens by itself with only the question about C. Choose "Об'єднати", tick "Для всіх…", choose "Пропустити". Expected: the panel closes by itself.
3. On a wide window, check that the buttons of a row and of the question are together, near their text.

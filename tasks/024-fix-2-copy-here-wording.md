# 024-fix-2: Plain wording of the "copy into the same folder" box

Status: done (PR #77, accepted 2026-12-10)
Task: 024 (PR #77). Push to the same branch `task/024-status-bar-and-results` (merge `origin/main` into it first).

## Goal
The author finds the text of `CopyNameBox` too wordy ("якось дуже по-шкільному"). He wants a plain title.

Now:
> Обидві панелі показують «DUO-test». Копія ляже поруч. Нова назва:

Should be:
> **Копіювання в поточну папку** (bold, as a title)
> Нова назва для «03»:

For F6 nothing changes (it is refused with the reason). For several selected items the box is not shown
(they get "(2)" without asking), as before.

## Also (author's test of the same night)
2. **Copy the items that can be copied.** 9 folders selected, one of them is the folder the other pane is
   inside ("3-Заміна і Кошик" while the right pane shows ".../3-Заміна і Кошик/Куди"). Now the whole task is
   refused: "Не скопійовано: папку «3-Заміна і Кошик» не можна скопіювати в саму себе", the other 8 are not
   copied. Should be: the 8 are copied, the one is a result group with its reason:
   "Скопійовано 8 з 9 · папку «3-Заміна і Кошик» не можна скопіювати в саму себе". The whole task is refused
   only when no item can be copied. Same for F6.
3. **Dismiss is an icon, not the word "Закрити"** (author agreed 2026-12-10): a small × right after the message text in the status bar, and next to
   "Повторити" in a failed panel row; tooltip "Прибрати повідомлення" / "Прибрати з панелі". Same hover look
   as the panel toggle.
4. **Fewer colours in the status bar** (author: "забагато кольорів, наляписто"). One colour accent per
   message at most: only the state word(s) ("Не скопійовано:", "Чекає на вашу відповідь:") are coloured (red /
   orange) and bold; the rest of the text is the normal text colour of the bar (not a lighter red/orange);
   links in the bar ("Подробиці", "Повторити") are the normal text colour with an underline, the accent blue
   only on hover; the × icon is the normal icon colour. Same rule for the panel rows. Light and dark.

## Acceptance criteria
1. Tests: 9 sources with one into itself make 8 copies and one group with the reason; all into themselves
   refuse the task. The two texts above (English source "Copy into the current folder" / "New name for “%1”:", Ukrainian in
   `duo_uk.ts`); the probe scene and its screenshots updated.
2. CI green on Windows, Linux and macOS (0 "error:", 0 "warning:", 0 "not ok").
3. A short section "Fix 2" in `reports/024.md`.

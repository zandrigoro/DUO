# 024-fix-1: macOS build, no dots, failed tasks stay and say what failed

Status: done (PR #77, accepted 2026-12-10)
Task: 024 (PR #77). Push to the same branch `task/024-status-bar-and-results`; the PR updates itself.
Do it after 023-fix-1 is in PR #76; then merge `task/023-selection` into this branch so it carries the fix.

## Goal
CI on macOS is red, and the author answered your two questions and tested the branch (2026-12-09).

## Scope
1. **macOS build** (Clang only): `src/app/transfer_probe.cpp:206: private field 'm_window' is not used
   [-Werror,-Wunused-private-field]`. Use it or remove it. Build with Clang warnings on before pushing if you
   can; GCC and MSVC do not report this one.
2. **State dots are removed** everywhere (status bar and panel rows), author: "не подобаються, займають
   зайве місце". The state is shown by the text colour as before (orange waiting, red failed). The columns
   keep lining up between the status bar and the panel rows.
3. **The toggle turns orange when DUO waits for an answer**: the ⌃/⌄ icon (and its hover background) uses the
   same orange as the waiting text, so the eye goes from the orange text to the orange button.
4. **A failed task stays in the panel until the user has seen it**: it does not leave when a later task
   finishes (rule 7 applies to it only after the panel has been open while it was shown). Its "Повторити"
   stays with it. (Your question 1; author agreed.)
5. **A failed row says what failed**: it keeps the "what" of the task, then the reason. Example from the
   author's screen: now "Не скопійовано | не вистачає місця (потрібно 13,4 ГБ, вільно 10,3 ГБ)", should be
   "Не скопійовано | 2 папки з «AZ» у «03» · не вистачає місця на C: (потрібно 13,4 ГБ, вільно 10,3 ГБ)".
   Same in the status bar line. Author: "не зрозуміло що не скопійовано, до чого це стосувалося?"
6. Your question 2 (red for "ви пропустили"): with no dots it is the text colour only; the user's own choice
   ("ви пропустили", "ви скасували") is **not red**, normal text colour. Red only for real failures.
7. **A failed row has "Закрити" next to "Повторити"** (author). It takes the row out of the panel and
   clears the line in the status bar; nothing else changes on disk. Same size and look as "Повторити".
8. **No duplicate when the panel is open** (author's screen: the running copy is shown in the panel and again
   in the status bar). While the panel is open the status bar does not repeat what the panel shows: it keeps
   only the toggle (and a message that is not about transfers, if any). The 2 px progress line on the status
   bar is hidden too. Closing the panel brings the line back.
9. **"From where and where to" must be readable at 780 px** (author: "не видно звідки й куди"). In rows and in
   the status bar:
   - the text starts with the places: "з «AZ» у «DUO-test» · 115 папок, 384 файли", so a cut takes the
     counts first; the counts show in the tooltip when cut;
   - a long folder name is shortened in its middle ("«Нові знімки з…2026»"), each name keeps at least
     its first 8 and last 6 characters; the full path is in the tooltip;
   - tighter number columns: kind about 96 px, bytes fit "999,9 ГБ з 999,9 ГБ" in the current font, percent
     fits "100%", time fits "ще ~59 хв", the button fits its text; measure, do not guess;
   - check at 780 px with the names of the author's screen ("AZ", "DUO-test") and with two 30-character names.
10. **Successful tasks do not stay in the panel** (author: "тільки засмічує панель"). This replaces rule 7:
   the panel holds only tasks that run, wait for an answer, or failed (failed ones until seen or closed). A
   finished task that is not a failure (all done, or part done because of the user's own choice or same files)
   leaves the panel at once; its result stays in the status bar line, with "Подробиці" there when needed,
   until the next task or action.

## Acceptance criteria
1. Tests: failed row text contains the task's "what" and the reason; a failed task survives a later finished
   task until the panel has been shown; "Закрити" removes it; a successful task leaves the panel at once and its line stays in the status bar; skip / cancel results are not in the failure colour.
2. Probe: no dots; panel open: the status bar shows no transfer line; at 780 px both names are visible in
   the running row and the status bar (with short names fully, with 30-character names shortened in the middle); columns still aligned (0-1 px) at 780 px and wide; toggle colour orange only while waiting.
3. Screenshots updated in `docs/screenshots/024/` for the changed scenes.
4. CI green on Windows, Linux and macOS: 0 "error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
5. A section "Fix 1" in `reports/024.md`.

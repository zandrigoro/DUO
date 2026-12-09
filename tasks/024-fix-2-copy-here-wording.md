# 024-fix-2: Plain wording of the "copy into the same folder" box

Status: open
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

## Acceptance criteria
1. The two texts above (English source "Copy into the current folder" / "New name for “%1”:", Ukrainian in
   `duo_uk.ts`); the probe scene and its screenshots updated.
2. CI green on Windows, Linux and macOS (0 "error:", 0 "warning:", 0 "not ok").
3. A short section "Fix 2" in `reports/024.md`.

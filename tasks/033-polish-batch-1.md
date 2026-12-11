# 033: Polish batch 1 (small fixes collected in docs/POLISH.md)

Status: open
Roadmap item: polish of C6/C7 (author's rule: small fixes go as one batch).
Depends on: 032 (PR #105).
Branch: `task/033-polish-batch-1`, new pull request.

## Goal
Seven small fixes in one pull request. Each is short; test each one, but run only the probe scenes they touch
(`docs/WORKFLOW.md`). When an item is done, remove it from `docs/POLISH.md` in the same pull request.

## Items
1. **No bold verbs** in the status bar and the panel rows ("Копіювання", "Скасовано:", "Скопійовано"… regular weight).
   A task that waits for a decision: the verb **and its description** ("Копіювання з «Звідки (9)» у «Куди» · 5 файлів")
   in the orange accent; bytes and % stay grey. Mockup: `docs/design/mockups/status-no-bold.html` (author).
   Card titles and buttons of the conflict card are not part of this item.
2. **An English UI for pictures and probes:** a start option (for example `--lang en` or `DUO_LANG=en`) that loads no
   translation, so pictures can be made in English without renaming files. Not shown in the UI (the language setting
   is C10). Default stays the system language.
3. **README picture:** replace `docs/screenshots/016/1-few-tabs-both-panes.png` in `README.md` with a current one:
   English UI (item 2), dark theme, both panes with a few tabs and real-looking folders (no personal names), at the
   laptop's built-in screen size. New file under `docs/screenshots/readme/`.
4. **`resize-probe` on the laptop's built-in screen** (it knows only the main monitor; WORKFLOW rule).
5. **Paste of 100,000 files from another program (Ctrl+V):** gap 75 ms, target 50 ms (report 031). Read the names off
   the window's thread, as a drop already does, or explain why not.
6. **Gaps of 170-222 ms** while a paste of a cut or a Retry works (report 029): find the cause; fix it if small,
   otherwise write the cause and leave it in POLISH.md.
7. **CI time on Windows:** the job came close to its 20-minute limit (report 032: build 14 min, then stopped in "Test long
   paths again"). Make it shorter (for example a build cache, or run the second long-path pass only for the tests that
   need it); raise the limit only if that is not enough, and say by how much.

## Acceptance criteria
1. Each item: done with a test or a number, or (items 5-7 only) the cause written and the item left in POLISH.md.
2. Screenshots (English, dark) for items 1 and 3 in `docs/screenshots/033/`.
3. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP". Windows job
   time before and after in the report. Wait for CI and read the logs before handing in the report.
4. `reports/033.md`.

## Manual checks for the author
1. Copy a folder where a file already exists: while the card waits, the status bar line is orange in its left part,
   nothing is bold.
2. The GitHub page shows the new English dark picture.

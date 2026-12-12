# 036-fix-1: CI red in two window tests, and two small things from the review

Status: done (Codex, CI green at 9c272d3, accepted 2026-12-12)
Fixes: task 036, PR #119 (branch `task/036-search-filters`). Push to the **same branch**; no new pull request.
First run `git fetch origin && git merge origin/main` on that branch (this file and `AGENTS.md` live in `main`).
Worker: Codex (the first task for it: read `AGENTS.md` first).

## What is wrong
CI run 48958607237 (commit bdba957) is red on all three systems, `tst_search_window`:
1. `filtersButtonCountsAndChipsShowTheFilters` (Windows, Linux, macOS): `chips->shownCount() == 2` never becomes true
   (tests/tst_search_window.cpp:390). On the author's machine it passed. Find out why the CI window differs (window or
   pane width, screen size of the CI runner, font, the moment the chips are laid out) and make the test and, if the
   code is wrong, the code right. Do not weaken what the test checks: two short filters must show as two chips when
   there is room; if the CI window is too narrow, give the window a known size in the test.
2. `iconViewMarksTheMatchedPart` (Windows only): "no part of the name is drawn in the accent colour" (line 616). Find
   out whether the icon view really does not paint the mark there or the test reads the wrong pixels / colour (for
   example the CI accent colour or the selection), and fix the cause.

## Two small things from the review
3. The unit box of the own size range ("MB") shows **no drop-down arrow** on Windows (screenshot
   `docs/screenshots/036/1-menu-size-dark.png`): the windows11 style draws it with a "Segoe Fluent Icons" glyph, which
   DUO's placeholder font hides (same cause as the ticks of 019 and the tick of 035). Paint the arrow, as
   `DropArrowButton` does.
4. Size groups 1-5 ticked (everything but "empty") read "over 0 B" / «понад 0 Б». Make it "not empty" / «непорожні».
   Add it to the chip text tests.

## Acceptance criteria
1. CI green on Windows, macOS and Linux at the new head: 0 " error:", 0 "warning:", 0 "not ok", true reasons for
   "# SKIP". Read the logs yourself before the report.
2. The cause of items 1 and 2 is named in the report (what differed on CI and why).
3. A screenshot of the unit box with its arrow (English, dark).
4. `reports/036.md` updated: the CI section filled in, a section "036-fix-1" with what changed, "New and changed texts"
   with "not empty". The report says the fix was done by Codex.

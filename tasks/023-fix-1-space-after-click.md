# 023-fix-1: Space keeps an item selected by a plain click

Status: done (PR #76, accepted 2026-12-10)
Task: 023 (PR #76). Push to the same branch `task/023-selection`; the PR updates itself.

## Goal
Your question in `reports/023.md` ("Space after a click"). Author's answer (2026-12-09): **a plain click or
an arrow only puts the cursor on an item; it is not a mark.** So Space on such an item **marks it (keeps it
selected) and moves down**. Space takes the selection off only an item the user marked himself before
(Space, Ctrl+click, Shift range, Ctrl+A, invert, rubber band).

Result: click a file, then Space five times: **5 items selected**.

## Acceptance criteria
1. Tests: click + Space ×5 gives 5; arrow + Space gives 1; Space on an item marked by Space, Ctrl+click,
   Ctrl+A or the band takes it off; in both views.
2. The other 023 tests still pass. CI green on Windows, Linux and macOS (0 "error:", 0 "warning:",
   0 "not ok", true reasons for every "# SKIP").
3. A short section "Fix 1" in `reports/023.md`.

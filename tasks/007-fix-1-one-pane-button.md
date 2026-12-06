# 007-fix-1: Separate "One pane" button

Status: done (PR #11)
Roadmap item: C2 (Qt), fix for task 007 (pull request #11, not merged yet)
Work on the **existing** branch `task/007-window-shell-qt` and push to pull request #11. First merge `origin/main` into it (it brings this task and the updated SPEC/DECISIONS). Add a section "Fix 1" to `reports/007.md`.

## Change requested by the author
After the manual check (everything else works): the **"One pane" button must be separate** from the "Side by side / One above the other" button (`docs/DECISIONS.md` 2026-12-06, `docs/SPEC.md` section 5 item 1).

## Scope
1. Core (`WindowLayoutState`): replace the 3-way cycle by two independent parts:
   - **layout**: side by side or stacked; operation `toggleLayout()` (side by side <-> stacked);
   - **one pane**: on/off; operation `setOnePane(bool)` (and/or `toggleOnePane()`).
   When one pane is on, only the active pane is shown; turning it off shows the chosen layout again. Pressing the layout button while one pane is on changes the remembered layout (shown when one pane is turned off). Defaults: side by side, one pane off. `changed()` once per real change, none for no-op. Keep a single place that answers "what is shown" (e.g. `shownMode()` returning side by side / stacked / one) so the window does not combine the two itself.
2. App: top bar has the layout button (its text shows the current layout: "Side by side" / "One above the other") and next to it a separate **checkable** "One pane" button (pressed look when on). Swap stays separate. Strings via `tr()`, Ukrainian complete; remove strings that are no longer used.
3. Tests (Core): defaults; toggle layout; one pane on/off returns the chosen layout; layout change while one pane is on is remembered; swap and active pane unchanged by these; notifications once / not on no-op. Remove the old cycle tests.

## Out of scope
Anything else in the window. Hotkeys.

## Acceptance criteria
1. Two separate buttons as above; the window holds no copy of the state (review).
2. Tests from Scope 3 pass; CI green on Windows, macOS, Linux; 0 warnings.
3. `lrelease` reports no unfinished Ukrainian entries.
4. Probes (Windows) still good: resize 10 px both edges 0 mismatched; startup warm median under 300 ms; first maximize at `--delay 0` 0 bad captures.
5. Screenshots in the PR: side by side, stacked, one pane on (from each layout).

## Manual checks for the author
1. Press the layout button: side by side <-> one above the other.
2. Press "One pane": only the active pane is shown, the button looks pressed. Press it again: the previous layout returns.
3. With "One pane" on, press the layout button, then turn "One pane" off: the new layout is shown.
Reply to the manager with: works / what is wrong, per number.

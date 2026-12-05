# 003a: Remove the automatic switch to one pane

Status: todo
Roadmap item: C2
Depends on: 003 (PR #3, not merged yet)

## Goal
The pane mode shown is always the mode the user chose. Remove the rule "window lower than ~760 px shows one pane".

## Context
- `docs/DECISIONS.md`, entry 2026-12-05 "No automatic pane mode switch by window size" (author decision after the manual check of task 003).
- `docs/SPEC.md` section 5, item 3 (updated): the mode changes only by the user.
- Manual check of 003 by the author (Windows): the automatic one-pane mode in a normal, non-maximized window was confusing. Other findings of that check (content lagging behind the frame during live resize; resize grab zone feeling offset from the frame) are Avalonia/Windows behaviour and are NOT part of this task.

## Where to work
On the existing branch `task/003-window-shell`, so pull request #3 is updated. First merge `origin/main` into it (it brings this task file and the updated SPEC and DECISIONS).

## Scope
1. `src/Core/Layout`: remove the height rule. Remove `OnePaneBelowHeight`, `EffectiveMode`, `IsOnePaneForced`, `WindowHeight` and `SetWindowHeight` if nothing else needs them; the shown mode is `ChosenMode`. Keep `MinWindowWidth`, `MinWindowHeight`, `MinPaneWidth`, `Next`.
2. `src/App`: the window no longer reports its height; the mode button shows only the chosen mode. Remove the `ModeForcedOneFormat` string from both `.resx` files.
3. Tests: remove the threshold tests; add a test that the shown mode equals the chosen mode for every mode (no size input exists any more). Keep cycle, swap and theme tests.
4. Update `reports/003.md`: add a section "Fix 003a" with what changed and how it was verified. Replace the screenshot `low-window-forced-one.png` with one of a low window (e.g. 1100x600) in side-by-side mode showing two panes.

## Out of scope
Live resize rendering, resize border width, custom title bar, anything else.

## Acceptance criteria
1. No code path changes the shown pane mode except the mode button (review; grep for 760 and `OnePaneBelowHeight` finds nothing in `src`).
2. A window of the minimum size 780x560 in side-by-side mode shows both panes (screenshot in the PR).
3. Tests updated as in Scope 3; CI green on Windows, macOS, Linux.
4. The two `.resx` files still have identical key lists.

## How to verify
```
dotnet build DUO.slnx
dotnet test DUO.slnx
dotnet run --project src/App
```

## Manual checks for the author
1. Make the window low (not maximized): the mode you chose stays (two panes stay two panes).
2. The mode button cycles: side by side -> one above the other -> one pane -> back, at any window height.
Reply to the manager with: works / what is wrong, per number.

# 007-fix-2: Layout button shows what it will do, and leaves "One pane"

Status: done (PR #11)
Roadmap item: C2 (Qt), fix for task 007 (pull request #11, not merged yet)
Work on the **existing** branch `task/007-window-shell-qt` and push to pull request #11. First merge `origin/main` into it. Add a section "Fix 2" to `reports/007.md`.

## Change requested by the author (manual check of 007-fix-1)
1. With "One pane" on, the layout button could still be pressed but nothing visible changed.
2. The button showed the **current** layout. It must show **what pressing it will give**.
Decision: `docs/DECISIONS.md` 2026-12-06 "Layout button"; `docs/SPEC.md` section 5 item 1. Two separate layout buttons were rejected by the author (too many buttons).

## Required behaviour
| State | Layout button text | Pressing it |
|---|---|---|
| side by side, one pane off | "One above the other" | switches to stacked |
| stacked, one pane off | "Side by side" | switches to side by side |
| one pane on, remembered layout side by side | "Side by side" | turns one pane off; two panes side by side |
| one pane on, remembered layout stacked | "One above the other" | turns one pane off; two panes stacked |

The "One pane" toggle button is unchanged (off -> on shows only the active pane; on -> off returns the remembered layout).

## Scope
1. Core: one operation for the layout button (e.g. `pressLayoutButton()`) implementing the table, and one query for its text (e.g. `layoutButtonTarget()` returning the layout the press will give), so the window does not compute either. `changed()` once per press.
2. App: button text from that query via `tr()` (reuse the existing "Side by side" / "One above the other" strings; Ukrainian complete).
3. Tests (Core): each row of the table; the "One pane" toggle still returns the remembered layout; notifications once per press.

## Acceptance criteria
1. Behaviour exactly as in the table (tests + screenshots of the four states in the PR).
2. CI green on Windows, macOS, Linux; 0 warnings; `lrelease` no unfinished entries.
3. Probes (Windows): resize 10 px both edges 0 mismatched; startup warm median under 300 ms; first maximize at `--delay 0` 0 bad captures.

## Manual checks for the author
1. Two panes side by side: the button says "One above the other"; press it: panes are stacked, the button now says "Side by side".
2. Turn "One pane" on: the button says the layout you had; press it: two panes in that layout, "One pane" is off.
Reply to the manager with: works / what is wrong, per number.

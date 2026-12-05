# Decisions

Format: date, decision, reason. Newest at the bottom.

- 2026-12-05 Stack: **Avalonia 12.x (C#/.NET)**. Slint excluded (drag and drop to and from other programs). Tauri not chosen (drag-out needs a third-party crate, copy only, no live events, does not meet inventory section 5). Prototype evidence: Avalonia drag and drop works with the standard API, effect and modifiers included.
- 2026-12-05 Several tabs (and panes) with the same path are allowed. Opening an already open folder, including by going up the directory tree, is ordinary navigation and does not switch to an existing tab.
- 2026-12-05 Minimum window size: 780x560 px. Consequence: the automatic switch to "stacked panes" by width (below ~780 px) never triggers; stacked mode is manual, and the automatic switch to "one pane" by height (below ~760 px) stays.
- 2026-12-05 Own search index in Core (own implementation, ideas from the Kensaku project, no code reuse). Wave 2.
- 2026-12-05 Workflow: manager session writes tasks and reviews; Claude Code does one task per pull request; author is involved only for decisions and manual checks.
- 2026-12-06 Window height rule: the automatic switch to one pane below ~760 px height applies only to the stacked mode. Side by side is never switched automatically (both panes fit at the minimum width 780 px). Default window size 1100x800. Reason: the author's check of task 003 showed the default 700 px window always showing one pane.
- 2026-12-06 No automatic pane mode switch by window size. The pane mode is always the one the user chose (side by side, stacked, one); a low window no longer forces "one pane". Reason: the author found the automatic switch confusing during the manual check of task 003; SPEC principles 4 and 6 (nothing automatic without the user knowing, predictability). Author decision (decision card), replaces the "~760 px height" rule above and the stacked-only rule just above. Fix: task 003-fix-1, problem 2.
- 2026-12-06 Content lagging behind the window frame during live resize on Windows is not acceptable (author). Task 004 investigates a fix (synchronous present during the drag); PR #3 is merged without it.

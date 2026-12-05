# Decisions

Format: date, decision, reason. Newest at the bottom.

- 2026-12-05 Stack: **Avalonia 12.x (C#/.NET)**. Slint excluded (drag and drop to and from other programs). Tauri not chosen (drag-out needs a third-party crate, copy only, no live events, does not meet inventory section 5). Prototype evidence: Avalonia drag and drop works with the standard API, effect and modifiers included.
- 2026-12-05 Several tabs (and panes) with the same path are allowed. Opening an already open folder, including by going up the directory tree, is ordinary navigation and does not switch to an existing tab.
- 2026-12-05 Minimum window size: 780x560 px. Consequence: the automatic switch to "stacked panes" by width (below ~780 px) never triggers; stacked mode is manual, and the automatic switch to "one pane" by height (below ~760 px) stays.
- 2026-12-05 Own search index in Core (own implementation, ideas from the Kensaku project, no code reuse). Wave 2.
- 2026-12-05 Workflow: manager session writes tasks and reviews; Claude Code does one task per pull request; author is involved only for decisions and manual checks.

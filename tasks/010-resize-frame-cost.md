# 010: Cheaper resize frames, then live tile reflow

Status: done (PR #21)
Roadmap item: C3 (Qt), follow-up of task 009 (live resize must stay perfect as the window gets real content)
Depends on: 009 (PR #18)

## Goal
Since the panes show real rows, one live-resize frame on Windows costs **15-25 ms** (empty panes: 10-15 ms), measured by the new frame timing of 009-fix-1 (`DUO_RESIZE_PROBE`, `tools/resize-probe`). Find where that time goes, make a resize frame fit in **16 ms** with rows in both panes, and then turn on **live tile reflow** in icon view (tiles move during the drag, not 100 ms after it). The author is very sensitive to how the window follows the mouse.

## Context
- `reports/009.md`, section "Fix 1": the frame table, and the ready two-line live reflow (`executeDelayedItemsLayout()` after `QListView::resizeEvent`), which added no measurable time.
- Candidates named there (not measured yet): the style's painting of rows and headers (`windows11` style), text drawing with the GDI font engine, the self-drawn sort arrow, layout of the whole window inside the resize step.
- Everything from 005/007/008/009 stays: content follows the frame (0 mismatched), startup, first maximize, list speed.

## Scope
1. **Measure first**: break one resize frame into parts (layout, each pane's list paint, header paint, other widgets, the native present) with the existing hook and, if needed, Qt's own timing or a profiler (say which). Put the breakdown in the report **before** changing anything, for: empty panes; 202 objects table; 202 objects icons; 101,000 objects table and icons.
2. **Fix the biggest costs** with the simplest changes that keep the look (for example: cache what does not change during a drag, avoid repainting parts that did not change size, avoid relayout of unchanged widgets, cheaper text or row drawing). No change of how the window looks; if a change would alter the look, describe it and stop for a decision.
3. **Live tile reflow**: add it (the 009-fix-1 change) once the frame budget allows it.
4. If 16 ms cannot be reached on this PC, stop at the best measured state and explain where the rest goes and what would be needed (the manager decides with the author).

## Out of scope
New features; a different style or font engine (that would change the look: report it as an option only); changes to the list's speed limits.

## Acceptance criteria
1. Breakdown table before and after, for all five cases of Scope 1.
2. `resize-probe --steps 10`, 6 runs per case, with 202 and 101,000 objects (table and icons in both panes): 0 mismatched, see-through and garbled; **no frame over 16 ms while dragging**, or the stop report of Scope 4.
3. Icon view: tiles move during the drag (screenshot sequence or short description with frame numbers).
4. list-probe, startup-probe (warm median), first maximize: still within the 005-009 limits.
5. CI green on Windows, macOS, Linux; 0 warnings.

## Manual checks for the author
1. Open a big folder (the list-probe folder) in both panes. Drag a window edge quickly and slowly: the content follows the edge exactly, with no jerks.
2. Switch one pane to icons and drag the edge slowly: tiles rearrange during the drag.

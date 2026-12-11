# 032: Drag and drop (part 2): tabs, folder tree, address segments, auto-scroll

Status: done (PR #105, accepted 2026-12-11)
Roadmap item: C7 Drag and drop (the rest after 031).
Depends on: 031 (PR #102). Use `makeDraggedFiles()` for every drag (a drag must not carry "Preferred DropEffect").
Branch: `task/032-drag-and-drop-2`, new pull request.

## Goal
Files can be dropped everywhere a folder is shown: on a tab, on a node of the folder tree, on a segment of the
address bar; folders can be dragged out of the tree; lists and the tree scroll by themselves near the edge.

## Context (author's feature inventory, "Перетягування", quoted)
"Скидання на вкладку: вона відкривається за секунду, далі можна скинути у її папку. … Дерево каталогів:
перетягування з дерева і в дерево (вузол підсвічується, згорнуті вузли розкриваються самі за секунду, дерево
прокручується біля краю). Скидання на сегмент адресного рядка кладе файли в цю папку. Скидання поза папкою нічого
не робить; підтвердження немає, захист — Ctrl+Z."

## Scope
1. **Tabs.** Holding a drag over a tab for about 1 s makes it the active tab of its pane; the drop then goes into
   its list as in 031. A drop right on the tab (without waiting) puts the files into that tab's folder. The tab is
   highlighted while the cursor is over it.
2. **Tree, as a target.** A node is highlighted under the cursor; a drop puts the files into that folder; a closed
   node opens after about 1 s of hovering; the same copy/move rule, keys, hint and refusals as 031.
3. **Tree, as a source.** A folder can be dragged out of the tree (to a pane, another node, a tab, other programs).
   The drag starts only after the drag distance; a click and the arrow still work as in 012.
4. **Address segments.** A drop on a segment (014) puts the files into that folder; the segment is highlighted. A
   hover does not open the segment's drop-down.
5. **Auto-scroll** of the table, the icon view and the tree when the cursor is near the top or bottom edge during a
   drag (speed grows closer to the edge).
6. Places where nothing can be dropped (the toolbar, the status bar, the "no folder" tab) show the "no" cursor and do
   nothing.
7. Also from 031: the spring-loaded tab and tree node work for drags coming from other programs too.

## Out of scope
Archives; dragging tabs to reorder them or to the other pane (later C5 work); drops on the Places list (later).

## Acceptance criteria
1. Tests (window, offscreen): tab activation after the hover time and not before; drop on a tab; tree highlight,
   open after the hover time, drop on a node, drag out of the tree (click and arrow still work); drop on a segment;
   auto-scroll moves the view; refused places.
2. On Windows for real: Explorer → a tree node and → a segment; a tree folder → Explorer; DUO → a tab of the other
   pane (hover, then drop into a subfolder of its list).
3. Screenshots in `docs/screenshots/032/`: **English UI, dark theme** (docs/WORKFLOW.md), the highlighted tab, tree
   node and segment.
4. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   Wait for CI and read the logs before handing in the report.
5. `reports/032.md`.

## Manual checks for the author
1. Drag a file over a tab of the other pane, wait a second: the tab opens; drop it into a folder of that list.
2. Drag a file onto a folder in the tree; hold it over a closed folder: it opens.
3. Drag a file onto a segment of the address bar: it goes into that folder.

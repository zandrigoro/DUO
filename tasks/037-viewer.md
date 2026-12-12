# 037: Viewer in the neighbour pane (pictures, text, folders, other files)

Status: done (PR #124, accepted 2026-12-12)
Roadmap item: C9 Viewer.
Depends on: 036 (done).
Branch: `task/037-viewer`, new pull request.

## Goal
With the cursor in one pane, the user presses F3 (or clicks "View") and the **neighbour** pane shows the item under the
cursor: a picture, a text file, a folder's contents, or an info card. Moving the cursor with ↑↓ or a click changes what
is shown at once, so the user walks through files and looks without opening them. The list pane stays as it is.
Source of truth for look and texts: the approved clickable mockup `docs/design/mockups/viewer.html` (4 scenes, English
switch). Where this file and the mockup differ, this file wins.

## Scope
1. **Toggle.** A "View" / «Перегляд» toggle button on the **action bar** (above the panes; author: the navigation row is
   already tight in a small window), lit while on, key **F3** (physical key, through the command catalog; tooltip names
   F3). It acts on the **active pane**: that pane is the source and the other pane shows the viewer. It is the action
   bar's first real button: the placeholder text "Action bar (acts on the active pane)" goes away. F3 again, Esc in the
   viewer or ✕ in the viewer header turn it off and give the neighbour pane back unchanged. The on/off state is
   remembered in the workspace (`state.json`). When the other pane becomes active while the viewer shows a file, the
   viewer turns off (item 6); F3 there starts it the other way round.
2. **Following the cursor.** The viewer shows the item under the list cursor of the source pane and changes when the
   cursor moves (keys, click, search results, icon view). Fast scrolling must not block the UI: loading runs off the UI
   thread, an older load is dropped when the cursor moves on, and the list stays smooth (probe in item 9).
3. **Viewer header** (pictures, text, other files): the file name, tools on the right, ✕. **Status line** of the viewer
   pane under it, as in the mockup.
4. **Pictures** (jpg, jpeg, png, gif (first frame is enough), webp, bmp, svg, ico; others through the Qt image plugins
   that exist): fitted to the pane by default and never scaled above 100 % when fitting; "Fit" / «Вмістити» and "100%"
   buttons; Ctrl+wheel zooms; at 100 % the picture scrolls. Status line: "1920×1080 · 2.4 MB · fitted" / «…· вміщено»
   or "· 100%". HEIC, RAW and full-screen view are out of scope (author: full screen later).
5. **Text** (txt, md, log, csv, tsv, json, xml, ini, yaml, code files, and any file whose first 8 KB look like text):
   monospace, line numbers in grey, "Wrap lines" / «Переносити рядки» toggle (off by default), "Encoding" /
   «Кодування» drop-down: detected (BOM, then valid UTF-8, else the system 8-bit code page; Windows-1251 must be in the
   list), can be changed by hand. **A big file opens at once**: a 2 GB log shows its first screen within 300 ms and is
   read in parts while scrolling; memory does not grow with the file size. Status line: "812,004 lines · UTF-8" (the
   line count may appear when counting finishes; until then "counting lines…"). Read only; no editing.
6. **Folder** (author, 2026-12-12): the viewer is not shown; the neighbour pane simply **goes into that folder in its
   current tab**, as an ordinary navigation (address, full list, everything works). Each such step is a normal history
   entry, so Back (Alt+←) returns the folder the pane had before. How many files, folders and bytes the folder holds is
   counted in the background and shown in the **status line of the source pane**: "“Reports”: 1,248 files, 37 folders,
   4.2 GB" (counting text while it runs; the count stops when the cursor moves on). When the cursor moves from a folder
   to a file, the viewer covers the neighbour pane again.
   **Moving to the neighbour pane** (Tab or a click in it) turns the viewer off; if it was showing a folder, the pane
   stays in that folder (this is how the user looks through folders and then works in the one they need).
7. **Other files**: a card in the middle: icon, name, "No preview for .pdf files" / «Для файлів .pdf перегляду немає»,
   size, modified, created (dates in the system short format), and an "Open (Enter)" / «Відкрити (Enter)» button that
   opens the file with the system app (same as Enter in the list). `..` and empty folders show nothing special.
8. **One pane mode**: F3 shows the viewer in place of the list; Esc brings the list back.
9. **Speed probe**: holding ↓ over a folder of 2,000 mixed pictures and texts on the laptop screen: no UI stall over
   50 ms; the big-file first screen time; resize of the window with the viewer open stays smooth (author is sensitive to
   live resize). Numbers in the report, per system that ran them.
10. **Ride along from `docs/POLISH.md`**: "Times line up in date columns" (two-digit hours with a 24-hour format, figure
    space padding for 12-hour, tabular digits). Move the item to "Done" there.
11. English texts of the mockup first, Ukrainian in `duo_uk.ts`; "New and changed texts" in the report.

## Out of scope
Full-screen picture view (later, author). PDF, Office, audio and video previews (wave 2). Editing text. HEIC/RAW.
Search inside the viewer. The flat view item of `docs/POLISH.md` (rides with the next search task).

## Acceptance criteria
1. Core tests: kind detection (by extension and by content sniffing), encoding detection (BOM UTF-8/UTF-16, plain UTF-8,
   Windows-1251 text), paged reading of a large file (line index built in parts, a line in the middle read correctly,
   memory bounded), folder counting (files, folders, bytes; cancel when the cursor moves).
2. Window tests: F3 toggles and moves sides; the action bar button and F3 act on the active pane; the viewer follows the cursor; a folder navigates the neighbour tab and Back
   returns the previous folder; Tab / click into the neighbour turns the viewer off and keeps the folder; Esc and ✕;
   one pane mode; the toggle state survives a restart; Fit / 100 %; wrap toggle; card "Open" calls the open action.
3. Probe numbers for item 9.
4. Screenshots (English, dark): a picture, a 2 GB log with line numbers, a folder with the count in the source status
   line, the card.
5. `duo_uk.ts` 0 unfinished, `tst_texts` passes; CI green on Windows, Linux and macOS (0 " error:", 0 "warning:",
   0 "not ok", true reasons for "# SKIP"); logs read before the report.
6. Item 10 test (09:03 with a 24-hour locale).
7. `reports/037.md` with "New and changed texts", worker named (Codex).

## Manual checks for the author
1. Open a folder of photos, F3, hold ↓: pictures change smoothly, the list does not stutter.
2. Put the cursor on a text file in Windows-1251: it reads correctly or becomes correct after choosing the encoding.
3. Walk over a few folders with F3 on, then Tab into the right pane: it stays in the last folder; Alt+← goes back.
4. Resize the window with a picture shown: no lag.

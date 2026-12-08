# 018: History journal ▾ (places visited in both panes)

Status: done pending fix 018-fix-1 (PR #46: tst_history crashes on macOS)
Roadmap item: C4 (Navigation), last part.
Depends on: 017 (PR #42: state saved to disk; StateStore pattern).

## Goal
The address field gets a ▾ button at its right edge. It opens one journal of the places visited in **both panes**, newest first, with search. Picking a place goes there (or opens it in a new tab). While the user types in the address (edit mode, Ctrl+L), the journal filters under the field, like an address bar in a browser. The journal is kept between runs, can be cleared, and its saving can be turned off. Data and actions live in Core; the window only shows them. Speed, live resize and startup stay as measured in 008-017.

## Context
- From the author's feature inventory, section 3 "Навігація", row "Історія" (quoted, these are the rules):
  - "Arrow ▾ at the right edge of the address field: **a common journal of places for both panes, with search**. A click goes there **in the current tab**, **Ctrl+click opens the entry in a new tab**. **Typing in address edit mode (Ctrl+L) filters the journal.**"
  - "**Kept between runs**; **entries are not duplicated by path and mode** (normal folder, recursive view, search). **'Clear history'** and the switch **'Save history'**. It is different from Back/Forward, which walk the path of one tab."
- Inventory section 12, "Історія закритих вкладок", point (8): "Privacy: one setting **'Save history' (on by default)** governs both lists, the visited folders and the closed tabs; **turning it off clears both**; 'Clear history' with one click; everything stays only on the computer."
- Back/forward per tab (013) is not changed and is still not saved.
- Open modes in lists (DECISIONS 2026-12-07, task 016-fix-2): plain click and Enter: current tab, list closes; Ctrl+click and middle click: new tab behind, list **stays open**, opened rows get a painted grey dot; Ctrl+Shift+click and Shift+middle click: new tab in front, list closes. A click outside only closes (`popup_replay`).
- Popups to build on: `FolderPopup` (014, search field, ↑ ↓ Enter Esc, dots) and `TabListPopup` (016, name + grey path rows).
- 017: `StateStore` (debounced writes on a worker thread, `QSaveFile`, broken-file rename, no write when unchanged), the app data folder, `--state` / `--no-state`, no state for probes and start options.
- Symbols outside the UI font cost the full font scan before the first paint: **paint** the ▾ (as the refresh and "All tabs" buttons do).

## Scope
1. **Core: `HistoryJournal`** (Qt Core only).
   - An entry: the target (kind + path; today only folder targets exist, but the key must include the kind so recursive view and search tabs fit later), the display path, the time of the last visit.
   - **Recorded**: every place that is actually shown in a tab of either pane: a move in the current tab (list, tree, address, segments, drop-downs, back / forward / up), a new tab when it is first shown, the start folders, and a vanished folder's nearest existing parent (015 rule) instead of the vanished one. Not recorded: a typed path that does not exist, a drive that is unavailable, a background tab that was never shown.
   - **No duplicates**: the key is the target kind + the path compared by the disk's case rules and normalized Unicode (as the rest of DUO). A second visit moves the entry to the top with the new time.
   - At most **1,000** entries; the oldest falls off.
   - **Filter**: case-insensitive, NFC; matches anywhere in the display path. Entries whose **folder name** matches come first, then those that match only in the path, each group newest first.
   - `clear()`, change notifications (one per real change, none on a no-op).
2. **Core: saving**.
   - A separate file `history.json` in the app data folder (next to `state.json`), with a `version` field, written the same way as `state.json` (debounced, worker thread, `QSaveFile`; broken file renamed to `history.json.broken-<date>` and an empty journal used, no message box).
   - Read **after the first paint**, not before it: the first window must not wait for it. A visit recorded before the file is read is merged in, not lost.
   - `--state <file>` puts `history.json` next to that file; `--no-state` and the probe / start-option runs of 017 use no history file.
   - **"Save history" setting**, on by default, saved in `state.json` under `settings`:
     - **Off**: `history.json` is deleted, the journal is cleared, and the **closed-tab stacks** are no longer written to `state.json` (they are written as empty; Ctrl+Shift+T still works within this run). While off, the journal still records in memory for this run, so ▾ and the filter keep working, but nothing is written.
     - **On again**: saving resumes from this moment.
3. **App: the ▾ button and the journal popup**.
   - ▾ at the right edge of the address field, always shown, in both looks (segments and edit). Painted, the same size and style as the ▾ of "All tabs". Tooltip "History" / "Історія".
   - A click opens the journal popup under the address field, as wide as the address field (at least the drop-down minimum):
     - a search field at the top, always shown, focused at once, hint "Search history" / "Пошук в історії";
     - rows: the folder name, then the display path in the placeholder (grey) colour, elided in the middle (as "All tabs");
     - the current folder of the active tab is not specially marked; the first row is selected when the list opens;
     - at most about 20 rows high, scrolls;
     - an empty journal shows one grey line "No history yet" / "Історія порожня"; a filter with no match shows "Nothing found" / "Нічого не знайдено";
     - the last row is a separate item **"Clear history…" / "Очистити історію…"** (not filtered). It asks once with a standard Yes/No question ("Clear the history of visited places?" / "Очистити історію відвіданих місць?"); Yes clears the journal and the file and closes the popup.
   - Keys: ↑ ↓ PgUp PgDn move; Enter goes there in the current tab; Esc closes; typing filters.
   - Mouse: the open-mode table of 016-fix-2 (Ctrl+click and middle click open behind and keep the popup open with the dot; plain and Ctrl+Shift close). A click outside only closes.
   - Going to an entry whose folder no longer exists follows the 015 rule (nearest existing parent with the vanished notice) and records the parent.
4. **App: filtering while typing the address** (edit mode, Ctrl+L or a click in the field).
   - As soon as the typed text differs from the current path, the journal filtered by the typed text shows in the same popup under the field, **without** its own search field and without "Clear history". The focus stays in the address field (the caret and the typing are not disturbed).
   - ↓ moves the selection into the list, ↑ from the first row returns to the field; Enter with a selected row goes to that entry; Enter with no selected row does what it does now (013 typed path). Esc closes the list first, a second Esc leaves edit mode (as now).
   - No match: the list hides (no "Nothing found" while typing).
   - The typed text is matched against the whole display path; a typed full path that exists still works exactly as in 013.
5. **Settings popup** (where "Show hidden" is, 008): a check item "Save history" / "Зберігати історію", on by default, saved in `state.json`. Turning it off asks nothing (the inventory says it clears both); show a status bar message for 5 s: "History cleared and no longer saved" / "Історію очищено, вона більше не зберігається".
6. Translations for every new text in `duo_uk.ts` (0 unfinished).

## Out of scope
The global "Closed tabs" list with search (inventory section 12, points 2-6; later); closed tabs as one list for the whole program (today: one stack per pane, as 016); bookmarks ★; search 🔍; recursive view and search entries (no such tabs yet); a history window; a key to open the journal other than ↓ in edit mode.

## Acceptance criteria
1. Core tests (`tst_history`):
   - recording: moves of every kind add or move up one entry; one notification per real change; no entry for a failed typed path, an unavailable drive, or a background tab never shown; a vanished folder records its parent;
   - no duplicates: the same folder by another letter case on a case-insensitive disk (Windows) is one entry, and two entries on a case-sensitive one (Linux); NFC and NFD forms of a name are one entry;
   - the limit 1,000 (the oldest falls off) and the order newest first;
   - filter: name matches before path-only matches, each newest first; case and NFC;
   - saving: round trip of the file; broken file renamed, empty journal, no second rename on the next start; a visit recorded before the file is read is kept after the merge; "Save history" off deletes the file, clears the journal, writes empty closed-tab stacks to `state.json`, and writes nothing while off; on again writes again;
   - `clear()`.
2. `click-probe` cases for the journal popup (left and right pane, real injected input): plain click, Ctrl+click, Ctrl+Shift+click, middle click, Shift+middle click, as the 016-fix-2 table; Esc and a click outside close and do nothing else.
3. Typing in the address: a test or probe case shows that typing part of a recorded path lists it, ↓ + Enter goes there, and Enter without a selected row still opens a typed existing path (013).
4. Speed, measured on this PC with **1,000** journal entries:
   - opening the popup: from click to painted under **50 ms**;
   - each typed character in the popup search and in the address: the list updated in under **16 ms** (longest stall);
   - startup-probe median with a 1,000-entry `history.json` the same as `main` within **±10 ms** (alternated runs, as 017); the history file is read after the first paint;
   - resize-probe: 0 mismatched, frames as `main`.
5. The ▾ is painted (no font character); no new font scan at start (startup-probe as above).
6. CI green on Windows, Linux **and macOS** (if a hosted runner is available), with test totals and no "not ok" line in any job log; read the GCC/Clang build logs, not only MSVC (017-fix-1 lesson). 0 warnings.
7. `lrelease`: 0 unfinished. Screenshots (Ukrainian UI): the popup with entries; the popup filtered; the list under the address while typing; the Settings popup with "Зберігати історію"; the "Clear history" question.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
click-probe build\src\app\Release\duo.exe
startup-probe --warm-only --runs 9     (alternate with main; with a 1,000-entry history.json)
resize-probe --runs 1 --steps 10
```

## Manual checks for the author
1. Walk through a few folders in both panes. Open ▾ at the right of the address: the places from **both** panes are there, newest at the top, each once.
2. Type a part of a folder name in the search field: the list narrows. Click an entry: you go there in the current tab. Ctrl+click two entries: two tabs behind, the list stays open.
3. Press Ctrl+L and type a part of a path you visited: the matching places show under the address. Press ↓ and Enter: you go there.
4. Close DUO and start it again: the journal is still there.
5. "Очистити історію…" at the bottom of the list: after Yes the list is empty.
6. Settings → untick "Зберігати історію": the journal is cleared. Restart: it is still empty, and closed tabs did not come back with Ctrl+Shift+T after the restart.

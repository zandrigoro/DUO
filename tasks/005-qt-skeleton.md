# 005: Qt 6 skeleton, and proof that live resize and startup are good

Status: done
Roadmap item: C0 (Qt)
Depends on: nothing (replaces the Avalonia skeleton)

## Goal
Replace the C#/Avalonia solution with a C++20 / Qt 6 Widgets skeleton that builds and tests on Windows, macOS and Linux, and **prove by measurement** that the window resizes without lag on Windows and starts fast. The stack was changed for exactly this reason (`docs/DECISIONS.md`, 2026-12-06), so the measurement is the most important part of this task.

## Context
- `docs/DECISIONS.md` 2026-12-06 (stack change), `docs/SPEC.md` section 4 (architecture rules) and section 10 (repository layout), `CLAUDE.md` (updated rules: Core uses Qt Core only; strings via `tr()` and `.ts` files).
- Previous measurements on Avalonia are in `reports/003.md`, section "Fix 1": a test tool pressed the mouse on the window edge, moved it in steps of 10 and 25 px, and captured the screen every ~30 ms, comparing the right edge of the top-right button with the caption's close button. Avalonia default: 8-33 % mismatched captures at 10 px steps (worst 19 px), 38-47 % at 25 px steps (worst 50 px). That tool was never committed; write it again (see Scope 5).
- The author's monitor: 2560x1080, 100 % scale, Windows 11. The author will judge by eye, so a hand-speed drag matters most.

## Scope
1. Remove the C#/.NET solution: `src/`, `tests/`, `DUO.slnx`, `global.json`, `Directory.Build.props` and .NET-only entries in `.gitignore`/`.editorconfig`. Git history keeps them.
2. New layout (SPEC section 10): `CMakeLists.txt` at the root; `src/core` (static library, links **Qt6::Core only**), `src/app` (executable `duo`, Qt6::Widgets), `tests` (Qt Test, links core only). C++20, warnings as errors on all three compilers (MSVC, Clang, GCC). Qt **6.12 LTS** (if CI cannot install 6.12, use the newest 6.x it can and say so in the report).
3. App: one main window titled from `tr()`, minimum size 780x560, default 1100x800, with the same simple layout as task 003 so resize is tested on real content: a top row of buttons (left group and one button at the right edge, as "Settings" was), an action bar placeholder, two pane placeholders side by side (each with a few labelled rows), and a 22 px status bar with text on the left and right. Placeholders only, no behaviour. Plain Qt Widgets with layouts; do not set a custom render backend.
4. Translations: `translations/duo_en.ts` (source) and `translations/duo_uk.ts` (Ukrainian), built with `qt_add_translations`; the app loads the system UI language. All visible text through `tr()`.
5. Measurement tool `tools/resize-probe/` (Windows only, not built on other OS, not part of the app): start `duo`, make it topmost, press the left button on the right edge, then on the left edge, move in steps (2 px = slow, 10 px = hand, 25 px = fast), capture the screen every ~30 ms on a second thread, and for each capture measure the gap between the right edge of the right-most top button and the caption close button (and, for the left edge, the left edge of the first button against the window's left frame). A capture is "mismatched" when the gap differs by more than 3 px from the value after release. Run each case 3 times. The tool may be C++ or a small script; it must be committed with a README of how to run it.
6. Startup time: measure cold and warm start of a Release build to the first painted window (e.g. the app writes a timestamp when the first paint event of the main window happens; the tool measures from process start). 5 runs each, report median.
7. CI (`.github/workflows/ci.yml`): configure, build Release, run tests on `windows-latest`, `macos-latest`, `ubuntu-latest`, installing Qt with `jurplel/install-qt-action` (pin the action version). Remove .NET steps and telemetry variables.
8. Update `README.md` (how to install Qt and build on each OS, simple steps for a beginner on Windows) and rewrite `.claude/skills/duo-conventions/SKILL.md` for C++/Qt (same rules as before: Core vs App, Platform layer, strings, physical-key hotkeys, paths, tests, commits).
9. Tests: at least one Qt Test in `tests` that runs on all three OS (e.g. a tiny Core function), so CI really runs tests. Check that the test step is not skipped.

## Out of scope
Porting the Core model (task 002) or the window shell behaviour (task 003): next tasks. Custom title bar. Themes.

## Stop and ask
If at hand speed (10 px steps) the Qt window shows more than 5 % mismatched captures, or any capture over 4 px, stop after measuring, try at most the documented Qt options (e.g. `Qt::AA_*` attributes, `QT_QPA_PLATFORM=windows:...` options), and write the numbers under "Blocked". Do not switch stacks or add other libraries.

## Acceptance criteria
1. No .NET or Avalonia files remain; Core links Qt Core only (check `target_link_libraries`).
2. CI green on Windows, macOS, Linux, with a real test run (test count in the log).
3. **Live resize on Windows:** slow (2 px) and hand (10 px) steps: under 5 % mismatched captures and none over 4 px, on both right and left edge. Fast (25 px) steps: numbers reported, and no see-through strip or ghost in any capture. Report a table like the one in `reports/003.md` Fix 1, plus the same numbers measured for the old Avalonia build if it can still be built from git history (optional, for comparison).
4. **Startup:** Release build, median warm start to first paint under 300 ms and cold start under 1 s on the worker's Windows PC; numbers reported.
5. All visible text comes through `tr()`; `duo_uk.ts` has every string translated (`lrelease` reports no unfinished entries).
6. Screenshots in the PR: the window, a mid-drag right edge, a mid-drag left edge.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then run `build/src/app/duo` (on Windows `build\src\app\Release\duo.exe`) and the resize probe as its README says.

## Manual checks for the author
1. Install Qt and build as the README says (or run the build the worker attaches, if any).
2. Drag the right edge, then the left edge, slowly and fast. Watch the title bar, the top-right button and the window edge.
3. Close and start the app a few times: does it open instantly?
Reply to the manager with: ok / what is wrong, per number.

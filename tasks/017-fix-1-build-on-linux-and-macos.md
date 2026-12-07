# 017-fix-1: the build fails on Linux and macOS

Status: done (PR #42, accepted 2026-12-07)
Fixes: task 017 (PR #42). Push to the same branch `task/017-save-workspace`; no new pull request.

## Problem
CI of PR #42 (head d4a8416): Windows green, **Linux and macOS red at the build step**, so no test ran there:

```
src/app/start_workspace.cpp:67:91: error: missing initializer for member 'duo::app::StartFolders::stateFile' [-Werror=missing-field-initializers]   (GCC, Linux)
src/app/start_workspace.cpp:67:91: error: missing field 'stateFile' initializer [-Werror,-Wmissing-field-initializers]   (Clang, macOS)
```

The aggregate initialization `StartFolders result{...}` lists only the first 7 fields; the new fields come after it.

## Scope
1. Fix the build: initialize `StartFolders` without a partial brace list (for example, fill the fields by name one by one, as the next lines already do for `stateFile` and `noState`). No warning suppression.
2. Then make **every test** pass on Linux and macOS in CI. They have never run there for this task. Watch especially `tst_state`:
   - the debounce timing on slow CI runners (do not loosen a check until it no longer tests anything; if a timing check needs more room, say how much and why);
   - the app data path on each OS (print it, as the report says);
   - window geometry and screens under the `offscreen` platform;
   - path case and `/var` -> `/private/var` on macOS (see 012-fix-2).
3. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, Linux and macOS (macOS if a hosted runner is available), with test totals and **no "not ok" line** in any job log. 0 warnings.
2. The report (new section "017-fix-1" in `reports/017.md`) gives the cause and, from the CI logs, the app data path printed by `tst_state` on Linux and macOS.
3. Lesson for the next tasks, also in the report: the Windows build (MSVC) does not catch `-Wmissing-field-initializers`; check GCC/Clang warnings by reading the CI logs before writing the report.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks on all three systems.

## Manual checks for the author
None beyond the ones of task 017.

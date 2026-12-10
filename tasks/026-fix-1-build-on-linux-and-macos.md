# 026-fix-1: the build fails on macOS (and Linux)

Status: done (PR #85, accepted 2026-12-10)
Fixes: task 026 (PR #85). Push to the same branch `task/026-clipboard`; no new pull request.

## Problem
CI of PR #85 (head d618c9b): **macOS red at the build step**, so no test ran there:

```
src/core/actions/file_clipboard.cpp:104:32: error: missing field 'source' initializer [-Werror,-Wmissing-field-initializers]
(same at lines 107, 118, 121, 124, 133)
```

`return {State::NoFolder};` and the like list only the first fields of `PasteResult`. GCC on Linux reports the
same warning. This is the third time this kind of error reached a PR (017, 020-fix-7, 026): MSVC does not report it.

## Scope
1. Fix the build without a partial brace list (for example, small named constructors or set the fields one by
   one). No warning suppression.
2. Then make every test pass on Linux and macOS in CI. They have not run there for this task yet.
3. Rule now in `docs/WORKFLOW.md`: before handing in the report, wait for CI on all three systems and read the
   job logs; write the result into the report (not "see the pull request").
4. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
2. Section "026-fix-1" in `reports/026.md`: the cause, and the test totals of each system from the CI logs.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks on all three systems.

## Manual checks for the author
None beyond the ones of task 026.

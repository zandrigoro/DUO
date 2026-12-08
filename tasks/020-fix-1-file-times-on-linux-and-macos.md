# 020-fix-1: two transfer tests fail on Linux and macOS

Status: done (PR #55, CI green on 3 OS at 564105c)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem
CI of PR #55 (head 0015511): Windows green, **Linux and macOS red**. The build has 0 warnings; 36 of 38 tests in `tst_transfers` pass, two fail the same way on both systems:

```
not ok 6 - modificationTimesKept()
  wanted: 2020/01/01 10:00:00.000[UTC] (kOld)
  found:  2026/12/08 12:12:30.650[UTC]            (tst_transfers.cpp:289)
not ok 24 - conflictReplaceIfNewer()
  wanted: "src-newer"
  found:  "dst-older"                              (tst_transfers.cpp:659)
```

Likely cause (the manager's reading, check it): the test helper `writeFile()` writes through a **buffered** `QFile`, then calls `setFileTime()` while the data is still in the buffer. On Linux and macOS the buffer is written at `close()`, after the time was set, so the file gets "now" as its time. Windows keeps a time set through the handle, so it passes there. Then both the source and the target files in the tests have "now" as their time: test 6 sees "now" on the copy, and in test 24 the source is not newer, so it is not replaced.

## Scope
1. Find the real cause and fix it. If it is the helper: flush (or close and set the time afterwards) before setting the time, and check in the helper that the time was really set (so a helper failure cannot look like an engine failure again).
2. Make sure the engine itself keeps file times on Linux and macOS: after the fix, test 6 must pass there with the real 1 MB block copy path (`LocalTransferFileSystem::copyFile`). If the engine has the same order problem, fix it there too.
3. Check every other test that sets a file time the same way.
4. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, Linux and macOS, with test totals and **no "not ok" line** in any job log. 0 warnings.
2. The report (new section "020-fix-1" in `reports/020.md`) gives the cause found and what changed.

## Not a problem (the manager accepts these deviations from task 020)
- No "Replace" for folder on folder (delete is task 021).
- A task with failed files ends as `Done` with its failures listed; `Failed` only for a task that did not start.
- The block stays while a finished task needs attention.
- An answered or resumed task goes on at once, even if another task runs.
- CopyFileEx on Windows.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks on all three systems: read each job log for "not ok" and "warning:".

## Manual checks for the author
None beyond the ones of task 020.

# 018-fix-1: tst_history crashes on macOS

Status: done (PR #46, accepted 2026-12-08)
Fixes: task 018 (PR #46). Push to the same branch `task/018-history-journal`; no new pull request.

## Problem
CI of PR #46 (head 2bcf00c): Windows and Linux green (14/14). **macOS red**: `tst_history` stops with **SIGTRAP** right after `ok 2 - theStartFoldersOfBothPanesAreRecorded()`, so inside the 3rd test, `everyKindOfMoveAddsOrMovesUpOneEntry`. Nothing is printed before the crash (no Qt message, no FAIL line).

```
14/14 Test #14: tst_history ......SIGTRAP***Exception:   0.48 sec
ok 1 - initTestCase()
ok 2 - theStartFoldersOfBothPanesAreRecorded()
```

A silent SIGTRAP on macOS is typical of the **libc++ hardening check**: an out-of-range `operator[]`, `front()`/`back()` on an empty container, or a similar bad index makes Apple's libc++ trap, while MSVC Release and libstdc++ let it pass silently (undefined behaviour that happens to work). It can also be a `qFatal`. Possible places to look first: a segment index computed from `segments().size() - 2`, the journal's top entry when the list is empty, `QTemporaryDir` paths under `/var/...` that resolve to `/private/var/...` (012-fix-2: the key or the display path may not match, and code that assumes a match may index past the end).

## Scope
1. Find the cause. Reproduce it on Linux with the same kind of check, so it can be debugged locally and stays caught:
   - build the tests once with `-D_GLIBCXX_ASSERTIONS` (libstdc++) or `-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE` (libc++), and/or with `-fsanitize=address,undefined`;
   - or run the macOS CI job with `QT_FATAL_WARNINGS` off and the test's own output in full (`-v2`) to see the last line before the trap.
   Fix the **code** (not the test), unless the bad index is in the test itself.
2. **Keep it caught**: add the hardening (`_GLIBCXX_ASSERTIONS`) to the Linux CI build of the tests, so an out-of-range index fails on Linux too, not only on macOS. If that makes another existing test fail, fix that bug too and list it in the report.
3. Nothing else changes.

## Acceptance criteria
1. The cause in the report: the file and line, and why Windows and Linux did not notice.
2. CI green on Windows, Linux and macOS, 14/14, no "not ok" line in any job log, 0 warnings.
3. The Linux CI job builds with `_GLIBCXX_ASSERTIONS` (shown in its log).

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="-D_GLIBCXX_ASSERTIONS"
cmake --build build
ctest --test-dir build --output-on-failure
```
Then the PR checks on all three systems.

## Manual checks for the author
None beyond the ones of task 018.

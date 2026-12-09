# 020-fix-10: macOS does not build

Status: done
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem
CI of PR #55 at 0d49548: Windows and Linux green, **macOS red at the build**. Clang has `-Wunused-lambda-capture`, which MSVC and GCC do not have:
```
src/app/transfer_probe.cpp:1012:26: error: lambda capture 'this' is not used [-Werror,-Wunused-lambda-capture]
src/app/transfer_probe.cpp:1075:26: error: lambda capture 'this' is not used [-Werror,-Wunused-lambda-capture]
```
So no test ran on macOS for fixes 8 and 9.

## Scope
1. Remove the unused `this` captures. Do not suppress the warning.
2. Grep the whole `src/` and `tests/` for other lambdas that capture `this` without using it.
3. fix-9 changed counting to walk folder by folder, but its speed was not measured. Re-run the fix-8 counting benchmark (100,000 files, 7 runs, alternated with the fix-8 commit) and report the median. The limit is +10 % over fix-7.
4. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, Linux and macOS. Read all three job logs: 0 "error:", 0 "warning:", 0 "not ok". Every "# SKIP" has a reason that is true on that system.
2. A short section "020-fix-10" in `reports/020.md`, with the counting numbers.

## Lesson for the report
Clang (macOS) has warnings that neither MSVC nor GCC give. Before writing a report, wait for the macOS job and read its log.

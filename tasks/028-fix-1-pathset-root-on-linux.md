# 028-fix-1: `tst_hardening` pathSet() fails on Linux and macOS

Status: open
Fixes: task 028 (PR #90). Push to the same branch `task/028-hardening`; no new pull request.

## Problem
CI of PR #90 (head aca5580), Linux and macOS jobs (same line on both):

```
not ok 2 - pathSet()
  wanted: true (other(root).holds(QString::fromLatin1(root) + QStringLiteral("a/b")))
  at: TestHardening::pathSet() (tests/tst_hardening.cpp:211)
```

The loop runs for the roots "/" and "C:/"; the log does not say which one failed.

## Scope
1. Find which root fails on Linux and why. If it is "/": that is a real bug (a history step or a delete in the
   root of a Linux or macOS disk would not be matched), fix `PathSet`. If it is "C:/": decide whether "C:/" is a
   root on Linux at all (it is not: it is a relative name "C:" there); then test the root of each system on
   that system, and say so in the report. Do not drop the "/" check.
2. Make the test say which root failed (`QVERIFY2` with the root, or a data-driven test).
3. Read the logs of all three jobs (macOS and Windows may show more); fix what they show.

## Acceptance criteria
1. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
2. Section "028-fix-1" in `reports/028.md`: the cause, and the test totals of each system from the CI logs.

## Manual checks for the author
None beyond the ones of task 028.

# 020-fix-2: the symbolic link test never runs

Status: done (PR #55, CI green on 3 OS at f5bb9e1, link test runs everywhere)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem
020-fix-1 is good: CI is green on Windows, Linux and macOS (head 564105c), with 0 "not ok" and 0 warnings.

But `symbolicLinksCopiedAsLinks` is **skipped on all three systems**, Linux and macOS included, with "cannot create a symbolic link here". The report expected CI runners to run it. Linux and macOS can always create a symbolic link, so the skip is a test bug:

```cpp
QVERIFY(writeFile(src(QStringLiteral("real/file.txt")), "r"));
if (!duo::tests::makeSymbolicLink(src(QStringLiteral("real")), src(QStringLiteral("dir/link"))))
    QSKIP(...);
```

Nothing creates the folder `src/dir` first, so making `dir/link` fails, and the test skips. Task 020 requires that links are copied as links and never followed. No test in CI checks this today.

## Scope
1. Create `src/dir` before making the links.
2. Make the checks real:
   - `dir/link` in the target is a link to the same target;
   - `dir/loop` (the link back up) is copied as a link, and the copy did not go into it (for example, there is no `dir/loop/link` or `dir/loop/loop` path in the target that is not itself a link, and the task ended `Done` with no failures);
   - the source of a copied link is unchanged.
   Line 395 (`!exists(...) || link.isSymLink()`) is always true after line 392: replace it with a check that can fail.
3. Keep the skip only for the case where making the link really fails (Windows without the right to create links). Print the reason.
4. If the test then fails on Linux or macOS, fix the engine, not the test.
5. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, Linux and macOS. In the Linux and macOS logs, `symbolicLinksCopiedAsLinks` is `ok` **without SKIP**. 0 "not ok", 0 warnings.
2. A short section "020-fix-2" in `reports/020.md`: the cause and whether the engine needed a change.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks: in the Linux and macOS job logs, find `symbolicLinksCopiedAsLinks` and check it has no `# SKIP`.

## Manual checks for the author
None beyond the ones of task 020.

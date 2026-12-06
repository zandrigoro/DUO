# 012-fix-1: Windows tree roots test fails on Linux and macOS CI

Status: todo
Fixes: task 012 (PR #26). Push to the same branch `task/012-folder-tree`; no new pull request.

## Problem
CI on PR #26 (head b71f8ef): `tst_folder_tree` fails on **ubuntu-latest and macos-latest**:
```
not ok 2 - rootOrder(windows)
  Compared lists have different sizes.
   Actual   (rootPaths(roots)) size: 3
   Expected (expectedPaths) size: 6
  at: TestFolderTree::rootOrder() (tests/tst_folder_tree.cpp:176)
```
Likely cause (check it): `folderTreeRoots()` is meant to be pure (the OS is an argument), but it
cleans paths with `QDir::cleanPath`, which follows the **host** OS. On Linux and macOS
`cleanPath("C:/")` gives `"C:"`, so the drive check `path.size() != 3` drops every drive and only
Home, Desktop and Documents are left.

## Scope
1. Make `folderTreeRoots()` give the same result for a given `os` argument on every host
   (e.g. recognise "X:", "X:/" and "X:\\" as a drive and store it as "X:/" without relying on
   the host's `cleanPath`). Fix the code, not the test data.
2. Check the rest of 012's Core code for the same kind of host dependence in code that takes
   the OS as an argument (path cleaning, case of drive letters, root matching by longest path).
3. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, macOS and Linux with test totals in the log; `rootOrder` passes all three
   data rows on every OS.
2. Short addition to `reports/012.md`: cause found and what was changed.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
None (the app on Windows does not change).

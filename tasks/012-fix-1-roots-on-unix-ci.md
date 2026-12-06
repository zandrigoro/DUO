# 012-fix-1: Windows tree roots test fails on Linux and macOS CI; more compact tree

Status: done (PR #26, accepted 2026-12-06)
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
3. **Compact tree (author, manual check of 012, 2026-12-06)**: "it could be somewhat more compact in width: the indent between levels is too large". Make the indent per level smaller: about the width of the drawn expand arrow plus a small gap (around 12 px at 100 % scale, scaled with the font / DPI; today it is the style's default). Arrows, the link mark, the soft path background, keyboard and click areas keep working; the arrow of a level stays left of the names of that level's children. The automatic width (widest name, at most a third of the pane) follows the smaller indent.
4. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, macOS and Linux with test totals in the log; `rootOrder` passes all three
   data rows on every OS.
2. Screenshot (Ukrainian UI) of the same deep folder as `docs/screenshots/012/2-deep-folder-path-background.jpg`, with the new indent; the indent value in px in the report.
3. resize-probe with the tree shown (202 objects) as in 012: 0 mismatched, frames not worse than 012.
4. Short addition to `reports/012.md`: cause found and what was changed.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
1. Show the tree and open a folder several levels deep: the levels are closer together than before, and the arrows and names are still easy to read and click.

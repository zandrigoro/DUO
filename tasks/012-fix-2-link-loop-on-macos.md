# 012-fix-2: link loop not detected on macOS

Status: done (PR #26, accepted 2026-12-06)
Fixes: task 012 (PR #26). Push to the same branch `task/012-folder-tree`; no new pull request.

## Problem
CI on PR #26 (head 39687e2, after 012-fix-1): Windows and Linux green, **macos-latest red**:
```
not ok 12 - linkBackToAncestorIsNotFollowed()
  type: QCOMPARE  message: Compared values are not the same
  wanted: 0   found: 2 (model.rowCount(loopAfter))
  at: tests/tst_folder_tree.cpp:396
```
The same test already failed on macOS in the first CI run of PR #26 (head b71f8ef, "not ok 11"); the manager's first review missed it.
Likely cause (check it): on macOS the temporary folder is under `/var/folders/...`, and `/var` is itself a symbolic link to `/private/var`. The link target is resolved to a canonical path (`/private/var/...`), but the ancestors are compared by their shown paths (`/var/...`), so the loop is not seen. In real use the same happens for any folder reached through a link in its path (macOS `/tmp`, `/var`, `/etc`; Linux bind mounts or a linked home), so the tree could expand a loop without end.

## Scope
1. Compare the resolved link target with the **canonical** paths of the node's ancestors (resolve the ancestors on the worker thread too, or keep each node's canonical path once it is known). A link into its own ancestor (or a folder that contains one) is not followed on every OS, whatever links are in the path above it.
2. Fix the code, not the test. Add a test row where the tree root itself is reached through a link (for example the temporary folder through a link made by the test), so the case is covered on Linux and Windows too, not only on macOS.
3. Nothing else changes.

## Acceptance criteria
1. CI green on Windows, macOS and Linux with test totals in the log.
2. Short addition to `reports/012.md`: cause found and what was changed.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
None.

# 005-fix-1: Windows CI cannot install Qt

Status: todo
Roadmap item: C0 (Qt), fix for task 005 (pull request #5)
Work on the **existing** branch `task/005-qt-skeleton` and push to pull request #5. Add a section "Fix 1" to `reports/005.md`.

## Problem
CI run on commit d1a02c4: macOS and Linux green (6 tests passed). **Windows red** at step "Install Qt": aqtinstall prints `ERROR : Failed to locate XML data for Qt version '6.11.3'` (and a checksum warning for `qt6_6113/Updates.xml`). So 6.11.3 cannot be installed by the action either, not only 6.12. Build and tests never ran on Windows.

## Scope
1. Make the Windows job install Qt, preferably **6.12.1** (same as local and the other OS). Options, in this order:
   a. `jurplel/install-qt-action` with `aqtsource` set to aqtinstall from git, **pinned to the commit** that contains the Qt 6.12 Windows repository fix (name the commit in the report).
   b. A small CI step that downloads the official archives from download.qt.io (as you did locally), verifies each against the published SHA-1/SHA-256, and unpacks them; cache the result.
   c. Only if a and b fail: the newest Qt 6 version the action can really install on Windows (verify it exists in the repository first), and say so in the report.
2. Do not change app code. Keep all three jobs building with warnings as errors and running the tests (`--no-tests=error`).

## Acceptance criteria
1. CI green on Windows, macOS and Linux on the head commit of PR #5; the Windows log shows the test totals (`# pass 6`) and the installed Qt version.
2. The report names the Qt version used on each OS and how it is installed.

## How to verify
Push and read the CI result of the pull request (all three jobs, their "Test" step).

# 020-fix-4: Windows shortcut files (.lnk) must be copied as files

Status: done (PR #55, CI green on 3 OS at ce0dc13 and c51b0f9)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request.

## Problem
The worker found this during 020-fix-3 (report, "Found, not fixed"), and the manager confirms it from the Qt 6 documentation. On Windows, `QFileInfo::isSymLink()` is also true for **shortcut files (`.lnk`)**. `QFileInfo::isSymbolicLink()` is true only for real symbolic links.

The transfer engine uses `isSymLink()` to decide what a link is:
- `transfer_worker.cpp:20`: `isLink()`;
- `transfer_names.cpp:17`: `existsAt()`.

So copying a `.lnk` (for example a shortcut from the Desktop) goes into `copyLink`. That makes a **symbolic link** to the shortcut's target instead of copying the small `.lnk` file. Without the right to create links, it fails. Shortcuts are very common on Windows, so this must be fixed before 020 is accepted.

## Scope
1. In the transfer engine, a link is `isSymbolicLink() || isJunction()`. A `.lnk` file is an ordinary file: copy its bytes, move or rename it like any file.
2. `existsAt()`: an object exists if `exists()` or it is a symbolic link (`isSymbolicLink()`), so a broken symbolic link still counts as taken.
3. Search `src/` for other `isSymLink()` uses that decide the **kind** of an object on Windows, and fix them the same way:
   - `qt_file_attributes_provider.cpp:18`;
   - `windows_file_attributes_provider.cpp:31`.
   Say in the report what each one changes for the user (for example, a link mark on a `.lnk` in the list). `qt_directory_lister.cpp:49` is used on Linux and macOS, where both calls are the same; check, and leave it if so.
4. Tests (Windows; they run only there, and the skip reason must be true):
   - copy a `.lnk` file. A real one can be made with PowerShell (`WScript.Shell` `CreateShortcut`) or by writing a minimal valid `.lnk`. Check that the copy is an ordinary file with the **same bytes**, that `isSymbolicLink()` is false on it, and that the task ended `Done` with no failures;
   - move a `.lnk` on one volume and to another (fake) volume: the same result;
   - a conflict on a `.lnk` offers the file-on-file choices.
5. Nothing else changes.

## About "38 з 19" (020-fix-3, problem 1)
The worker could not reproduce it, and added a check that done never exceeds the total in every transfer test. It also fixed a related bug ("Готово: 0 файлів" after a same-volume move with Replace). This is accepted. If the author sees it again, he will send the exact steps.

## Acceptance criteria
1. A `.lnk` file is copied and moved as an ordinary file, with tests.
2. CI green on Windows, Linux and macOS: 0 "not ok", 0 warnings, no new SKIP except the Windows-only `.lnk` tests on Linux and macOS.
3. A section "020-fix-4" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Then the PR checks, reading each job log.

## Manual checks for the author (after this fix)
1. Copy a shortcut from the Desktop to a folder with F5. Expected: it is copied, and it still opens its program when double-clicked.

# 028: Hardening of file operations (part 1): no freeze, Recycle Bin limit, long paths, bad names

Status: done (PR #90, accepted 2026-12-10)
Roadmap item: C6 (hardening after the transfer queue; `docs/design/transfer-pitfalls.md`, part B).
Depends on: 027 (PR #88).
Branch: `task/028-hardening`, new pull request.

## Goal
Large and unusual cases of copy, move and delete behave as calmly as small ones: the window never stops, no
file is deleted for good by surprise, and long or impossible names fail one by one with a reason.

## Problems (measured or found earlier)
1. **The window stops** on F5, F6 or Delete with very many items: the queue resolves the real path of every
   source on the UI thread (report 023: F5 on 100,000 files 13 s; Delete on 80,000 files 9.6 s).
2. **Recycle Bin limit (Windows).** A file bigger than the Recycle Bin's maximum size is deleted for good
   without a word: `QFile::moveToTrash` cannot tell (noted while reviewing 022). The author's rule: nothing is
   deleted for good without the question of 022 ("…буде **видалено назавжди**").
3. **Long paths (pitfalls B6).** Paths over 260 characters on Windows: DUO must list, copy, move, rename and
   delete them. Check the app manifest (`longPathAware`) and the `\\?\` prefix where Win32 calls need it.
4. **Names the target cannot hold (B7)**, from Linux or macOS or a ZIP to NTFS / exFAT / FAT: `: * ? " < > |`,
   a trailing dot or space, `CON`, `NUL`, `COM1`…, names over 255 UTF-16 units (or 255 UTF-8 bytes on Linux).
   Each such item fails alone with the reason "Назва недопустима на цьому диску"; the task goes on (the
   decision "impossible items are skipped with a reason, the rest is copied").
5. **Left-over `.duo-*.tmp` (B10)**: when the target vanishes mid-copy, the failure reason names the left-over
   file so the user can delete it; the next copy does not trip over it.
6. **Free space with many small files (B11)**: the check adds one cluster per file (the target's block size).
7. Small: CI `actions/checkout` to the current major version (Node.js 20 is deprecated, report 027).

## Scope
1. Move the per-source path work of problem 1 off the UI thread (or make it fast enough). Target: pressing F5,
   F6 or Delete on 100,000 selected files shows the status bar line within 200 ms and no frame of the window
   takes longer than 50 ms while the task is prepared. Measure before and after.
2. Problem 2: before moving to the Recycle Bin on Windows, find the items that will not fit (the drive's
   Recycle Bin size, `SHQueryRecycleBin` / the per-volume limit, or `IFileOperation` with a recycle check: your
   choice, say why). Such items get the question of 022 for them only ("N файлів не вміщаються в Кошик і буде
   видалено назавжди"); the rest go to the Recycle Bin. Linux/macOS: say in the report whether the same can
   happen there.
3. Problems 3-6 as described, each behind the Platform layer where it is OS-specific.
4. Problem 7.

## Out of scope
macOS `copyfile` with metadata (B8), cloud placeholders (B9), sparse files and copy-on-write (B12): task 029.

## Acceptance criteria
1. A probe (or test) with 100,000 files: time to the first status bar line and the longest frame, before and
   after, in the report. The targets of Scope 1 met on the worker's Windows machine.
2. Tests: a file bigger than a (fake) Recycle Bin limit gets the question; the rest go to the Trash; Cancel
   deletes nothing. On Windows CI one real check if a small Recycle Bin size can be used safely; otherwise say
   why not.
3. Tests with a 300-character path: list, copy, move, rename, delete, Ctrl+Z (Windows; on Linux/macOS a long
   path where the system allows it).
4. Tests: each kind of bad name of problem 4 fails alone with the reason; the other files are copied.
5. Tests for problems 5 and 6.
6. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   Read the CI logs before handing in the report.
7. `reports/028.md`.

## Manual checks for the author
1. Select a folder with very many files (for example 100,000 small ones; the worker's probe can make them), press
   F5: the window keeps moving at once.
2. Delete a very big file (bigger than your Recycle Bin size, see Recycle Bin → Properties): DUO asks before
   deleting it for good.

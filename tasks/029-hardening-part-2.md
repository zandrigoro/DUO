# 029: Hardening of file operations (part 2): cloud files, macOS metadata, fast copies, paste of 100k

Status: done (PR #95, accepted 2026-12-10)
Roadmap item: C6 (hardening; `docs/design/transfer-pitfalls.md`, part B, items 8, 9, 12; notes of report 028).
Depends on: 028 (PR #90).
Branch: `task/029-hardening-2`, new pull request.

## Goal
Copying says plainly when it downloads files from the cloud, keeps what macOS stores beside a file, uses the
fast copy the disk offers, and the window stays alive when 100,000 files are pasted.

## Problems
1. **Cloud placeholders (B9).** OneDrive "Files On-Demand", iCloud, Dropbox: reading a cloud-only file downloads it.
   Counting, the conflict scan and the free-space check must read names, sizes and times only, and that must not
   start a download. **No question** (the status bar already shows the size and the time):
   while cloud-only files are being downloaded, the task's line in the status bar and the panel says so in plain
   words, for example "Завантаження з OneDrive · 1,2 з 2,4 ГБ · залишилось 3 хв", so the user understands why it
   is slower and can cancel. Windows marks such files with `FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS` (and
   `…_OFFLINE` / `…_RECALL_ON_OPEN`); macOS and Linux: say what you found and what you did.
   A move inside the same cloud folder downloads nothing.
2. **macOS metadata (B8).** The block copy drops extended attributes (Finder tags, comments, quarantine flag,
   resource forks). On macOS copy with `copyfile(3)` (`COPYFILE_DATA | COPYFILE_XATTR | COPYFILE_SECURITY`, and
   `COPYFILE_CLONE` on APFS) behind the Platform layer, keeping progress and cancel.
3. **Sparse files and copy-on-write (B12).** Linux: try `copy_file_range` (and `FICLONE` where it works) before
   the block loop. Windows keeps `CopyFileEx`.
4. **Paste and "Повторити" of 100,000 files** still look at each object on the window's thread (report 028). Same
   targets as 028: status bar line within 200 ms, no gap over 50 ms while preparing.
5. **One gap of about 640 ms during F5** after the preparation (report 028, also with 3,000 files). Find the cause
   and remove it, or explain why it cannot be.

## Out of scope
Network disks and FTP; the transfer panel look; drag and drop (C7).

## Acceptance criteria
1. Tests with a fake cloud-only file (the Platform layer says "cloud-only"): counting and the scan do not open
   its content; the line names the download while such files are copied; Cancel stops it.
2. On the worker's Windows: a real OneDrive folder if there is one (say if not); then the author's manual check.
3. macOS CI: a copied file keeps an extended attribute (for example `com.apple.metadata:_kMDItemUserTags`);
   progress and cancel still work.
4. Linux CI: a sparse file stays sparse after a copy (allocated blocks compared), where the CI disk allows it;
   otherwise a true SKIP reason.
5. The bulk probe of 028 extended to paste and "Повторити": numbers before and after in the report. The 640 ms gap:
   cause and result.
6. CI green on Windows, Linux and macOS: 0 " error:", 0 "warning:", 0 "not ok", true reasons for "# SKIP".
   **Wait for CI and read the logs before handing in the report** (`docs/WORKFLOW.md`).
7. `reports/029.md`.

## Manual checks for the author
1. If you use OneDrive: in File Explorer right-click a big folder → "Звільнити місце" (Free up space), then copy
   it with F5 in DUO: the status bar says that the files are downloaded from OneDrive, with the size and time.

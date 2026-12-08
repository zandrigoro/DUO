# Copy and move: known pitfalls

Collected by the manager on 2026-12-08 from other file managers' bug trackers and from OS documentation. Each item has a priority:
- **A**: can lose or damage data. Must be handled before task 020 is accepted (task 020-fix-9).
- **B**: wrong or surprising result, no data loss. Goes into its own hardening task after 020.
- **C**: later, or only a note.

## A: can lose data
1. **The same file under two paths.** `C:\A` and `c:\a`, a `subst` drive, a junction or symlink to the same folder, `\\localhost\c$\…`, an 8.3 short name, a bind mount on Linux. If the source and the target are the same object, "Нові" (replace) or a move would delete the only copy. Compare **file identity**, not path text: volume serial + file ID on Windows, `st_dev` + `st_ino` on Unix. If source == target, nothing happens and the result says so. Apply the same check to "into itself" (below) and to the overlap rule of 020-fix-7.
2. **Into itself through a link.** Copying `C:\A` into `C:\X\J`, where `J` is a junction to `C:\A\sub`, recurses without end. The "into itself" check must resolve real paths (canonical, links resolved) on both sides.
3. **Links in a move.** Total Commander had a bug: a move followed a junction, moved the files of the junction's target and deleted them from there ([forum](https://www.ghisler.ch/board/viewtopic.php?p=148803)). DUO copies links as links (020-fix-2). Still to check, on Windows:
   - a **cross-volume move** of a folder that contains a junction and a directory symlink removes only the **link** in the source, never the target's content. `DeleteFile` fails on a directory junction; it needs `RemoveDirectory`, which removes the junction only;
   - a test with a real junction (`mklink /J`), which no test makes today.
4. **Timestamp precision and the "same file" rule.** The new conflict design (`transfer-conflicts.md`, section 1) treats equal size + equal time as "same file", and "Новіші з двох" compares times. File systems keep times with different precision:
   - FAT32: 2 s;
   - exFAT: 10 ms;
   - NTFS: 100 ns;
   - ext4 and APFS: 1 ns.

   A file copied to a USB stick and back comes back up to 2 s "older". Rules:
   - compare times **to the coarser precision of the two volumes** (2 s when either side is FAT; 10 ms for exFAT; else 1 µs);
   - "Новіші з двох" uses the same rounding, and equal after rounding means "same time";
   - FAT keeps **local** time: after a daylight-saving change, the same file can differ by exactly one hour. Treat an exact ±1 h difference, with the same size, on a FAT/exFAT volume as **different**. Do not guess; just never auto-replace it under "Новіші з двох". This is a known Total Commander option. Note it in the report.
5. **Files over 4 GB onto FAT32.** Such a copy fails after writing 4 GB, or worse. Check before the start: when the target file system is FAT32 (`QStorageInfo::fileSystemType()`, through the Platform layer), each file ≥ 4 GiB is refused with "Файл більший за 4 ГБ: диск FAT32 такого не вміщує". The rest of the task goes on.

## B: wrong or surprising, no data loss (hardening task after 020)
6. **Long paths (over 260 characters) on Windows.** Explorer creates them, then skips such files when copying ([Microsoft](https://support.microsoft.com/en-ca/help/2891362/a-file-copy-operation-fails-when-files-or-folders-have-long-paths-in-w)). DUO must copy, move and list them. Check the app manifest (`longPathAware`), the `\\?\` prefix for `CopyFileEx`, `MoveFileEx` and `RemoveDirectory`, and add a test with a 300-character path.
7. **Names that the target cannot hold.** From Linux or macOS to NTFS, exFAT or FAT:
   - `: * ? " < > |`;
   - a trailing dot or space;
   - `CON`, `NUL`, `COM1`…;
   - names over 255 UTF-16 units, or over 255 UTF-8 bytes on Linux.

   Each fails alone with a clear reason, "Назва недопустима на цьому диску". The task goes on.
8. **macOS metadata.** The Qt block copy drops extended attributes: Finder tags, comments, the quarantine flag, resource forks ([Apple forum](https://developer.apple.com/forums/thread/761587), [Eclectic Light](https://eclecticlight.co/2025/12/17/which-extended-attributes-does-macos-tahoe-preserve/)). On macOS use `copyfile(3)` (`COPYFILE_DATA | COPYFILE_XATTR | COPYFILE_SECURITY`, and `COPYFILE_CLONE` on APFS: instant and space-free) behind the Platform layer. This also speeds macOS up.
9. **Cloud placeholders (OneDrive "Files On-Demand", iCloud, Dropbox).** Reading a cloud-only file downloads it. Copying a folder of them can pull many GB from the internet ([Microsoft](https://learn.microsoft.com/en-us/OneDrive/files-on-demand-windows)). Counting and the conflict scan must not open file **contents** (names, sizes and times only), and that must not trigger a download. Before a copy that would download more than, say, 100 MB of cloud-only files, the card says how much will be downloaded and asks. Windows marks these files with `FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS`.
10. **Partial `.duo-*.tmp` after a crash or an unplugged drive.** When the target vanishes mid-copy, the `.tmp` cannot be removed. The failure reason names the left-over file, so the user can delete it. The next copy into that folder does not trip over it: it is a different random name.
11. **Free space with many small files.** The check uses byte sizes; the disk uses whole clusters. A margin of one cluster per file, from the target's block size.
12. **Sparse files and copy-on-write file systems** (Btrfs, XFS, APFS). The block copy writes every zero and uses full space. On Linux try `copy_file_range` (and `FICLONE` where it works) before the block loop.

## C: notes for later
13. Hard links are copied as separate files, the same as Explorer and Total Commander. Note it in the docs.
14. **Creation time.** It is not kept by most tools. Decide later (settings, C10).
15. **Clock skew on network shares** makes "newer" misleading. A note in the conflict card's tooltip is enough.
16. **NTFS alternate data streams.** They are kept by `CopyFileEx` on Windows and lost to FAT and to other OSes. Expected; no action.
17. **Optional verification** after copying (read back and compare a hash) is a setting for later. TeraCopy and Total Commander have it.

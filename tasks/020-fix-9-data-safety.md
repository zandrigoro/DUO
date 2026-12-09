# 020-fix-9: data safety (pitfalls A1–A5)

Status: done (PR #55; Windows and Linux green at 0d49548, macOS build in fix-10)
Fixes: task 020 (PR #55). Push to the same branch `task/020-transfer-queue`; no new pull request. Do it after 020-fix-8, in the same session.

## Why
The manager collected the known ways copy and move lose data in other file managers and OSes: **`docs/design/transfer-pitfalls.md`**. Items A1–A5 can lose or damage data in DUO and must be handled before 020 is accepted. Items B and C are later tasks; do not do them here.

## Scope
Do exactly items **A1–A5** of `docs/design/transfer-pitfalls.md`:
- **A1:** the same file under two paths. Use identity, not path text: a Platform call `fileIdentity(path)`.
- **A2:** into itself through a link. Real paths on both sides.
- **A3:** links in a cross-volume move. Junction removal, plus a test with a real `mklink /J` junction.
- **A4:** timestamp precision.
  - Compare to the coarser precision of the two volumes. The "same file" rule and "Новіші з двох" use it.
  - An exact ±1 h on FAT/exFAT is never auto-replaced.
  - The volume's file system type comes from the Platform layer.
- **A5:** files ≥ 4 GiB onto FAT32 are refused per file, before writing.

## Tests
- **A1:** the target reached through a `subst`-like alias, a junction (Windows) or a symlink (Unix), and through different letter case on Windows. Nothing is deleted, and the result says "той самий файл".
- **A2:** a junction or symlink loop: refused before the start.
- **A3:**
  - a cross-volume move (fake volume) of a folder that contains a junction to a folder outside it. The junction is gone from the source; the outside folder and its files are untouched;
  - the same with a directory symlink.
- **A4:** the rounding rule as unit tests: FAT 2 s, exFAT 10 ms, NTFS, and ±1 h on FAT. Use a fake file system type; no real FAT disk is needed.
- **A5:** a fake FAT32 target, one file of 4 GiB + 1 byte (sparse, or fake size), refused with the text, while the other files are copied.

## Acceptance criteria
1. A1–A5 handled, each with the tests above.
2. CI green on Windows, Linux and macOS: 0 "error", 0 warnings, 0 "not ok", and every SKIP has a reason that is true on that system.
3. A section "020-fix-9" in `reports/020.md`.

## How to verify
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Manual checks for the author
None new. Fix 8's checks cover the visible part.

---
name: duo-conventions
description: Coding and architecture rules for the DUO file manager (C++20, Qt 6 Widgets, CMake). Use when implementing or reviewing any DUO code: Core vs App split, Platform layer, strings, hotkeys, paths, tests, commits.
---

# DUO conventions

Apply on every DUO task.

## Layout
- `src/core`: static library `duo_core`, logic and state only. Links **Qt6::Core only** (no Qt Gui, no Qt Widgets, no other UI library). State lives here, not in windows. Public headers in `src/core/include/duo/core/`, namespace `duo::core`.
- `src/app`: the `duo` program (Qt Widgets), namespace `duo::app`. Widgets only present Core state.
- `tests`: Qt Test programs; they link `duo_core` (and Qt6::Test), never the app.
- `translations`: `duo_uk.ts` (Ukrainian), `duo_en.ts` (English plural forms only).
- `tools`: Windows-only measurement tools, not part of the app.

## Rules
1. OS-specific code only behind interfaces in the Core Platform layer (`src/core/.../platform`): trash, open with default app, file icons, drives, credentials, file identity, cloud state, attributes, shell integration. One implementation per OS, chosen at startup. No `#ifdef Q_OS_*` or system calls elsewhere, except Qt start-up configuration in `src/app/main.cpp`.
2. No hard-coded path separators: use `QDir`, `QFileInfo`, `QDir::toNativeSeparators` for display. Case sensitivity depends on the disk. Compare names in normalized Unicode (`QString::normalized(QString::NormalizationForm_C)`).
3. Every user-visible string goes through `tr()` (or `QCoreApplication::translate`) and is translated in `translations/duo_uk.ts`; `lrelease` must report 0 unfinished. Refresh with `cmake --build build --target update_translations`. No user-visible literals in Core. Wording follows `docs/TEXTS.md` (one sentence, colon before what/why, no arrows, DUO never says "I"); `tst_texts` checks the .ts file.
4. Hotkeys are bound to physical keys (scan codes / `QKeyEvent::nativeScanCode` or key position), so Ctrl+C/Z/F work in the Ukrainian layout. All commands come from one command catalog (menus, hotkeys, palette).
5. File operations go through the transfer queue service. Never block the UI thread; long work runs on worker threads with cancellation.
6. Lists must stay smooth at 100,000 rows: model/view (`QAbstractItemModel`), no per-row widgets, no heavy per-row work on the UI thread.
7. Nothing runs without the user knowing: no telemetry, no network calls, no auto-update unless the task says so.
8. Simple over clever. No features outside the task.
9. C++20, warnings as errors on MSVC, Clang and GCC (`duo_warnings` target). Qt Widgets with layouts; no custom render backend.
10. Behaviour from the inventory becomes a test.

## Process
- Branch `task/NNN-name`, small commits in English, tests with code, report in `reports/NNN.md`, pull request at the end.
- Build and test: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`, `cmake --build build --config Release`, `ctest --test-dir build -C Release --output-on-failure`.
- Only when a task changes window layout, painting of the panes, or startup: re-run `tools/resize-probe` and `tools/startup-probe` and report the numbers. Otherwise do not run them (author, 2026-12-10: they move the mouse on his screen and take long).
- Never invent results; state what was not run.

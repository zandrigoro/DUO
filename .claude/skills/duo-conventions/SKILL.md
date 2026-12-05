---
name: duo-conventions
description: Coding and architecture rules for the DUO file manager (C#/.NET, Avalonia). Use when implementing or reviewing any DUO code: Core vs App split, Platform layer, strings, hotkeys, paths, tests, commits.
---

# DUO conventions

Apply on every DUO task.

## Layout
- `src/Core`: logic only. No Avalonia, no UI types. State lives here, not in windows.
- `src/App`: Avalonia views and view models; they only present Core state.
- `tests/Tests`: tests for Core and for behaviour from the inventory.

## Rules
1. OS-specific code only behind interfaces in `Core/Platform` (trash, open with default app, file icons, drives, credentials, file identity, cloud state, attributes, shell integration). One implementation per OS, chosen at startup.
2. No hard-coded path separators. Use `Path` APIs. Case sensitivity depends on the disk. Compare names in normalized Unicode (NFC).
3. Every user-visible string goes to resource files (English source, Ukrainian translation). No literals in views or Core messages.
4. Hotkeys are bound to physical keys (so Ctrl+C/Z/F work with the Ukrainian layout). All commands come from one command catalog.
5. File operations go through the transfer queue service. No blocking the UI thread; long work is async with cancellation.
6. Lists must stay smooth at 100,000 rows: virtualization, no per-row heavy work on the UI thread.
7. Nothing runs without the user knowing: no telemetry, no network calls, no auto-update unless the task says so.
8. Simple over clever. No features outside the task.

## Process
- Branch `task/NNN-name`, small commits in English, tests with code, report in `reports/NNN.md`, pull request at the end.
- Never invent results; state what was not run.

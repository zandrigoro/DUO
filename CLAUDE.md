# DUO: instructions for Claude Code (worker)

## What this project is
DUO is a cross-platform (Windows / macOS / Linux), open-source, two-pane file manager, written from scratch.
Three pillars: **convenience, speed, simplicity**.
Stack (decided by the author 2026-12-06, replaces Avalonia): **C++20 with Qt 6 Widgets (Qt 6.12 LTS), CMake**. Do not propose other stacks.
The earlier C#/Avalonia code (tasks 001-003, in git history and PR #3) is reference only: port ideas, not code.
Feature source of truth: `docs/SPEC.md` (frame) and the author's feature inventory (sections 1-14), quoted in each task when needed.
The old C#/WPF code is reference only and is never ported.

## How work is organised (read `docs/WORKFLOW.md`)
A **manager** (a separate Claude session) writes tasks in `tasks/NNN-name.md` and reviews your result.
You are the **worker**: you do exactly one task per session.

1. Read the task file you were pointed to, then `docs/SPEC.md` sections it references.
2. Work on a branch named `task/NNN-short-name`. Never commit to `main` directly.
3. Do only what the task says. If something is unclear and blocks you, stop and write the question in the report (section "Blocked"). Do not guess silently.
4. Build and run the tests. CI must be green on Windows, macOS and Linux.
5. Write `reports/NNN.md` (format in `docs/WORKFLOW.md`), commit it with the code, push the branch, open a pull request titled `NNN: <task title>`.
6. Never invent results. If something was not run or not measured, say so plainly in the report.

## Language
- Code, identifiers, comments, commit messages, README, reports: **English**.
- UI strings: only through Qt translation (`tr()` + `.ts` files), never shown untranslated. English is the source language; Ukrainian is the first full localization.
- How UI texts are worded (status bar, panel, cards): `docs/TEXTS.md`. English is written first and must read naturally; it is never translated from Ukrainian.
- Messages to the author (only when you are really blocked): **Ukrainian**, simple words. The author is a beginner.

## Architecture rules (from SPEC section 4)
- State lives in `Core`, separate from any window. The window only shows that state.
- `Core` must not reference any UI library: it may use Qt Core only (no Qt Gui, no Qt Widgets).
- Everything OS-specific goes behind interfaces in the Platform layer (`Core/Platform`), with one implementation per OS. No direct system calls elsewhere.
- Transfer queue is a separate service; one command catalog for all menus, hotkeys and the palette.
- Paths and names: no hard-coded slashes; case sensitivity depends on the disk; compare names in normalized Unicode.
- Hotkeys bind to **physical keys** so they work in the Ukrainian layout.
- Own database (SQLite) for tags, comments, collections, folder profiles and the search index (when the task says so).

## Build folder on the author's laptop
Repository `C:\Users\AZ\DUO`, build folder `build-ninja` (Ninja, Release, from "Developer PowerShell for VS 2022"),
shared with Codex; commands in `AGENTS.md`. Do not make another build folder.

## Working rules
- Prefer the simplest solution. Do not add features that are not in the task or in SPEC.
- Do not enable anything without the user knowing (telemetry, network calls, auto-update).
- Ask before destructive actions outside the repository folder.
- Small commits with clear English messages. Never commit build output, secrets or large generated data.
- Tests come with the code. Behaviour from the inventory becomes a test.

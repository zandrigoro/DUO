# Workflow: manager and worker

## Roles
- **Author** (the project owner, a beginner): decides what is not in SPEC, checks how the app looks and feels, merges pull requests only if he wants to. Talk to him in Ukrainian, simply.
- **Manager** (a Claude session): keeps `docs/ROADMAP.md` and `docs/DECISIONS.md`, writes tasks, reviews pull requests, writes follow-up tasks. Does not write feature code.
- **Worker** (Codex since 2026-12-12, before that Claude Code; rules in `AGENTS.md` and `CLAUDE.md`): does one task, opens one pull request. Never two workers at the same time.

## The loop
1. Manager picks the next item from `docs/ROADMAP.md` and writes `tasks/NNN-name.md` (status `todo`).
2. Worker implements it on branch `task/NNN-name`, writes `reports/NNN.md`, opens a PR.
3. CI builds and tests on Windows, macOS, Linux.
4. Manager reviews: acceptance criteria, CI, SPEC rules, report honesty. Verdict: **accept** (merge, mark task `done`, update the roadmap) or **changes needed** (write a fix task or comment on the PR).
5. The author is involved only when: a decision is needed that SPEC does not cover; a manual check is required (look and feel, drag and drop with real programs, Linux and macOS behaviour); or the manager is blocked.

## Task file format (`tasks/NNN-name.md`)
```
# NNN: Title
Status: todo | in-progress | review | done
Roadmap item: <id>
## Goal
## Context   (SPEC sections, inventory quotes the worker needs)
## Scope     (what to do) / Out of scope (what not to do)
## Acceptance criteria   (checkable, numbered)
## How to verify         (exact commands)
## Manual checks for the author  (if any; short, numbered)
```

## Report format (`reports/NNN.md`)
```
# Report NNN
## What was done
## How it was verified      (commands run and their real results)
## Not done / not verified  (plainly)
## New and changed texts  (only when user-visible texts changed: English and Ukrainian, before / after / where; see docs/TEXTS.md)
## Deviations from the task and why
## Blocked / questions
## Notes for the next task
```

## Rules
- One task, one pull request. Keep them small enough to review.
- CI red means the task is not done.
- Small fixes (a line of text, a colour, an arrow) are collected in `docs/POLISH.md` and given to the worker as one batch, or with the next bigger task that touches the same place, never one by one (author, 2026-12-10). A batch of its own only when it has at least 8 items; until then the items wait or ride along with the next feature task. Features from the roadmap come first (author, 2026-12-11). For a small task the worker runs the tests and only the probe scenes that the change touches. `resize-probe` and `startup-probe` (they move the mouse and take long) only when the task changes window layout, pane painting or startup, or the task asks for them.
- Screenshots committed to the repository show DUO **in English and in the dark theme** (author, 2026-12-10: GitHub visitors read English). Add Ukrainian or light pictures only when the task checks Ukrainian texts or the light theme, and name them so (`…-uk`, `…-light`).
- Probes and scripts that open real DUO windows on the author's computer put them on the laptop's own (built-in) screen, not on the second monitor (author, 2026-12-10). If a probe cannot tell which screen is built-in, add a way to choose the screen and say in the report which one was used.
- Before handing in the report, wait for CI on all three systems and read the job logs (" error:", "warning:", "not ok", "# SKIP"). The Windows build (MSVC) does not show GCC/Clang warnings such as `-Wmissing-field-initializers`; they break the Linux and macOS builds. The report gives the CI result, not "see the pull request".
- Every text the user reads follows `docs/TEXTS.md` (author, 2026-12-11). English is the main language: the English text is written first and must read naturally, never as a translation from Ukrainian. A task that adds or changes such texts lists them in the report section "New and changed texts"; the manager checks them before accepting.
- A criterion that cannot be checked by a test or a command goes to "Manual checks for the author".
- Decisions made by the author or the manager go to `docs/DECISIONS.md` with the date.

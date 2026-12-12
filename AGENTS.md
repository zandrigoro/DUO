# DUO: instructions for coding agents (Codex and others)

You are the **worker** of this project. Since 2026-12-12 the code is written by Codex; a manager (a separate Claude
session) writes the tasks and reviews the pull requests. One task at a time; never two workers at once.

Read, in this order, and follow them fully (they are written for "Claude Code" but apply to you word for word):
1. `CLAUDE.md`: what DUO is, the stack (C++20, Qt 6.12 Widgets, CMake), language rules, architecture rules.
2. `docs/WORKFLOW.md`: how a task is done, the branch name, the report format, the checks before handing in.
3. `.claude/skills/duo-conventions/SKILL.md`: coding and architecture rules (Core vs App, Platform layer, strings,
   hotkeys, paths, tests, commits).
4. `docs/TEXTS.md`: how every UI text is written (English first, then Ukrainian in `translations/duo_uk.ts`).
5. The task file you were pointed to (`tasks/NNN-name.md`) and the parts of `docs/SPEC.md` and `docs/DECISIONS.md` it
   names.

Short version of the rules that are easy to miss:
- Work on the branch the task names (`task/NNN-short-name`), never on `main`. Open one pull request titled
  `NNN: <task title>`.
- Do only what the task says. If something blocks you, stop and write the question in the report ("Blocked").
- Build, run all tests, and **read the CI logs on Windows, macOS and Linux** before you hand in the report
  (0 " error:", 0 "warning:", 0 "not ok", a true reason for every "# SKIP"). Red CI is never "done".
- Never invent results: what was not run or not measured is said plainly in `reports/NNN.md`.
- Write in the report that the worker was Codex.
- Probes that open real DUO windows run on the laptop's built-in screen.
- No telemetry, no network calls, nothing enabled without the user knowing. Never commit build output or secrets.

Build and test on the author's laptop (one folder for every worker, author 2026-12-12): the repository is
`C:\Users\AZ\DUO`, the build folder is `build-ninja` (Ninja, Release), configured with **Visual Studio 18 (2026), x64**: run from a shell
opened with `& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64`
(not the VS 2022 or x86 shell: mixing them breaks the link).
Use this folder; do not make another one. The program is `build-ninja\src\app\duo.exe`.
```
cmake -S . -B build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
```
Other machines: see `docs/BUILDING.md`.

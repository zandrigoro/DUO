# Manager handoff (for a new manager chat)

You are the **manager** of the DUO project. The author is a beginner and writes in Ukrainian: answer in Ukrainian, simply, with exact steps. Involve him only for decisions SPEC does not cover and for manual checks.

## Where things are
- Repository: https://github.com/zandrigoro/duo (public since 2026-12-06, GPL-3.0; attach with add_repo, push access, one shallow clone). Local `gh` may not work in the manager session: read PRs through `git ls-remote` (refs/pull/N/head) and `git fetch`.
- Process: `docs/WORKFLOW.md`. Roadmap: `docs/ROADMAP.md`. Decisions: `docs/DECISIONS.md`. Frame: `docs/SPEC.md`. Tasks: `tasks/`. Worker reports: `reports/`.
- Feature inventory (source of truth for behaviour, author's Claude Doc, sections 1-14): https://claude.ai/artifact/6d3tCxj3dwuf4HCaKsuDF5 . The worker cannot read it: quote what it needs inside each task.
- Stack comparison sheet (history): https://claude.ai/artifact/PCnsHh4xCBdaQwrBYLq38y

## Start of every new chat
1. Clone the repo, read `docs/ROADMAP.md`, `docs/DECISIONS.md`, the newest files in `tasks/` and `reports/`.
2. Find open pull requests (`git ls-remote origin | grep pull`). If one is waiting, review it (skill duo-review). Otherwise write the next task (skill duo-task-brief).
3. Tell the author in one short message where things stand and the single next action for him.

## Rules learned
- CI is visible to the manager: `gh api repos/zandrigoro/duo/commits/<sha>/check-runs` and `gh api repos/zandrigoro/duo/actions/jobs/<id>/logs`. Very short checks (a few seconds) mean the steps were skipped: investigate. The Linux build step has hung twice (task 011 adds a job timeout).
- Never trust the worker's report alone: check the code against each acceptance criterion.
- Record every author decision in `docs/DECISIONS.md` with the date.
- Author does merges (button on the pull request page) after the manager accepts.
- The manager pushes docs only to its own `claude/*` branch and opens a docs pull request, assigned to the author; never to `main` directly.
- **Before every new task, tell the author in simple words what will change in the program (what he will see), as a short list** (author's wish, 2026-12-06).
- Write a decision into `docs/DECISIONS.md` only after the author has chosen; for real choices give him one decision card with a recommendation.
- Each stack-level task, or a task that changes window layout, pane painting or startup, must measure: live resize (`tools/resize-probe`, 0 mismatched, frames under 16 ms), warm start under 300 ms, first maximize 0 bad captures, list speed (`tools/list-probe`).
- When accepting a task that adds something the user can see, update the "What works today" list in `README.md` in the same docs pull request. The README is the public face of the project (author, 2026-12-08): keep it short, honest about the early state, and in plain English.
- Read **every** "not ok" line and the build step of all three CI jobs: MSVC does not catch GCC/Clang warnings such as `-Wmissing-field-initializers` (017).
- The manager session cannot change repository settings, topics or delete branches (proxy and auto mode refuse): give the author the clicks.
- On review, read the report section "New and changed texts" and read the English first (main language, must be natural, never a translation from Ukrainian), then check every line against `docs/TEXTS.md` (author, 2026-12-11: control the status bar texts every time). A broken line is a change request, not a POLISH item.

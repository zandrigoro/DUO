# startup-probe (Windows only)

Measures the time from starting `duo.exe` to the first painted main window. It is a test
tool, not part of DUO.

## How to run

Build DUO in Release (see the main README), then in the DUO folder:

```powershell
.\build\tools\startup-probe\Release\startup-probe.exe .\build\src\app\Release\duo.exe
```

Options: `--runs N` (default 5), `--work DIR` (scratch folder, default `%TEMP%\duo-startup-probe`),
`--warm-only`, `--cold-only`, `--app-args "ARGS"` (added to the DUO command line, for example
`--app-args "--left C:\Big"` to start with a big folder in the left pane).

## What it does

- It sets the environment variable `DUO_STARTUP_PROBE` to a file path and starts `duo.exe`.
  With this variable DUO writes the wall clock time to that file right after the first paint
  of the main window has been handled, then quits (`src/app/startup_probe.cpp`). Without the
  variable DUO does nothing of the kind.
- The time is measured from just before `CreateProcess` to that timestamp.
- **Warm start**: one start that is not counted (it loads the files into the Windows file
  cache), then N counted starts. Prints every value and the median.
- **Cold start** (approximation): for each run the whole app folder (`duo.exe`, Qt DLLs and
  plugins) is copied with unbuffered I/O into a new folder and started from there, so the
  app's own files come from disk, not from the file cache. Windows' own DLLs stay cached;
  a start right after a reboot can be slower.

## Saved state (task 017)

DUO keeps its state in `state.json` (see `reports/017.md`). Started by a probe (any
`DUO_*_PROBE` variable) or with start folder options (`--left`, `--tabs`, ...), DUO reads and
writes no state unless `--state <file>` is given, so a probe never touches the user's file.
To time a start with a saved state: `--app-args "--state C:\path\state.json"`; for a start
without one: `--app-args "--no-state"`. The startup probe quits right after the first paint;
DUO may write the file once on that exit (when what it holds changed).

The save time is measured inside DUO: with `DUO_STATE_PROBE=<out file>` and `--state <file>`,
DUO saves 20 times after the start and writes the snapshot time (UI thread), the write time
(worker thread) and the longest event-loop gaps to that file (`src/app/state_probe.h`).

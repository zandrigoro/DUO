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

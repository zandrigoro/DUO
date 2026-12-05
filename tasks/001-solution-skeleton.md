# 001: Solution skeleton and CI

Status: done
Roadmap item: C0

## Goal
A buildable, testable .NET solution with the agreed layout, running in CI on Windows, macOS and Linux. No features yet.

## Context
- `docs/SPEC.md` sections 4 (architecture) and 10 (repository layout).
- Stack: C# / .NET with Avalonia 12.x. Use the latest stable .NET SDK that CI can install (target `net10.0`); if `net10.0` is not available on a CI runner, stop and report instead of switching versions silently.

## Scope
1. Solution `DUO.sln` (or `.slnx` if the SDK creates it by default) with three projects:
   - `src/Core`: class library, **no reference to Avalonia**. Contains one tiny type to prove the layout works: `AppInfo` with a `Name` property returning `"DUO"`.
   - `src/App`: Avalonia 12.x desktop app. One empty main window titled "DUO". Window title and any visible text come from a resource file (`Resources/Strings.resx`, English), not from code literals.
   - `tests/Tests`: xUnit test project referencing `Core`. One test checking `AppInfo.Name`.
2. `.editorconfig` (C# conventions, LF line endings, UTF-8, 4-space indent), `.gitignore` for .NET and IDE files, `Directory.Build.props` with `Nullable` enabled, `ImplicitUsings` enabled, warnings as errors for the Core project only.
3. Set `AVALONIA_TELEMETRY_OPTOUT=1` in CI and mention it in `README.md` for local builds.
4. `README.md`: what DUO is (3 lines), how to build and run (`dotnet build`, `dotnet run --project src/App`), how to run tests.
5. Make the existing `.github/workflows/ci.yml` pass: it already builds and tests on three OS once a solution file exists. Fix it only if it is wrong; say so in the report.

## Out of scope
Any file-manager feature, theming, custom title bar, localization beyond the one resource file, installers.

## Acceptance criteria
1. `dotnet build` succeeds on a clean checkout on Windows, macOS and Linux (CI green on all three).
2. `dotnet test` passes with at least one test, on all three OS.
3. `src/Core` has no package or project reference to Avalonia (check the `.csproj`).
4. Running `dotnet run --project src/App` opens an empty window titled "DUO" (title from the resource file).
5. `README.md` commands work as written.
6. No build output or `bin/`, `obj/` folders are committed.

## How to verify
```
dotnet build
dotnet test
dotnet run --project src/App
```

## Manual checks for the author
1. On your Windows PC: clone the branch, run `dotnet run --project src/App`, confirm an empty window titled DUO appears. (Send the manager one line: works / does not work, plus the error text if any.)

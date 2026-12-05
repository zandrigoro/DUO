# DUO

DUO is a cross-platform (Windows, macOS, Linux), open-source, two-pane file manager.
It is written from scratch in C# / .NET with Avalonia.
Three pillars: convenience, speed, simplicity.

## Requirements

- [.NET SDK 10](https://dotnet.microsoft.com/download) (the projects target `net10.0`).

Avalonia collects anonymous build telemetry by default. Turn it off before building:

```
# Windows (PowerShell)
$env:AVALONIA_TELEMETRY_OPTOUT = "1"

# macOS / Linux (bash, zsh)
export AVALONIA_TELEMETRY_OPTOUT=1
```

CI sets this variable for every build.

## Build and run

```
dotnet build
dotnet run --project src/App
```

## Run tests

```
dotnet test
```

## Layout

- `src/Core`: logic and state, no UI library.
- `src/App`: Avalonia desktop app.
- `tests/Tests`: xUnit tests.
- `docs/`: SPEC, decisions, roadmap, workflow.

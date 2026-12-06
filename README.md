# DUO

DUO is a cross-platform (Windows, macOS, Linux), open-source, two-pane file manager.
It is written from scratch in C++20 with Qt 6 Widgets, built with CMake.
Three pillars: convenience, speed, simplicity.

## Requirements

- A C++20 compiler: Visual Studio 2022 (Windows), Xcode command line tools (macOS), GCC 11+ or Clang 14+ (Linux).
- CMake 3.22 or newer.
- Qt 6.7 or newer, with the Qt Tools (Linguist) part. The project uses **Qt 6.12 LTS**.

## Build on Windows, step by step

1. Install **Visual Studio 2022 Community** (free). In the installer tick the workload
   **"Desktop development with C++"**. It also installs CMake.
2. Install **Qt**:
   - Download the **Qt Online Installer** from https://www.qt.io/download-qt-installer (it asks for a free Qt account).
   - Choose the folder `C:\Qt` (the default).
   - In the component list open **Qt > Qt 6.12.1** and tick **MSVC 2022 64-bit**. Nothing else is needed.
3. Open the Start menu, find **"Developer PowerShell for VS 2022"** and open it.
4. Go to the DUO folder (change the path to where you cloned it):

   ```powershell
   cd C:\path\to\duo
   ```

5. Configure (once), build and test:

   ```powershell
   cmake -S . -B build -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64
   ```

   ```powershell
   cmake --build build --config Release
   ```

   ```powershell
   ctest --test-dir build -C Release --output-on-failure
   ```

6. Run DUO:

   ```powershell
   .\build\src\app\Release\duo.exe
   ```

   The build copies the Qt DLLs next to `duo.exe` (with `windeployqt`), so a double click on
   `duo.exe` in Explorer works too.

## Build on macOS

1. Install the Xcode command line tools: `xcode-select --install`.
2. Install CMake (for example `brew install cmake`) and Qt 6.12.1 for macOS with the Qt Online Installer.
3. Build and test:

   ```
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos
   cmake --build build
   ctest --test-dir build --output-on-failure
   open build/src/app/duo.app
   ```

## Build on Linux

1. Install a compiler, CMake and the OpenGL headers Qt needs, for example on Ubuntu:
   `sudo apt install build-essential cmake libgl1-mesa-dev libxkbcommon-dev`.
2. Install Qt 6.12.1 for Linux (gcc 64-bit) with the Qt Online Installer
   (distribution packages are often older than Qt 6.7).
3. Build and test:

   ```
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/gcc_64
   cmake --build build
   ctest --test-dir build --output-on-failure
   ./build/src/app/duo
   ```

## Translations

All visible text goes through `tr()`. English is the source language; `translations/duo_uk.ts`
is the Ukrainian translation (`translations/duo_en.ts` holds English plural forms only).
After changing UI text, refresh the `.ts` files and translate the new entries with Qt Linguist:

```
cmake --build build --target update_translations
```

The app uses the system UI language and falls back to English.

## Layout

- `src/core`: logic and state (static library, Qt Core only, no UI).
- `src/app`: the `duo` program (Qt Widgets).
- `tests`: Qt Test tests for Core.
- `translations`: `.ts` translation files.
- `tools`: Windows-only measurement tools (`resize-probe`, `startup-probe`), not part of the app.
- `docs`: SPEC, decisions, roadmap, workflow.

# Pilot

A lightweight, offline, portable **Auto Clicker** and **Key Presser** for Windows 10/11 (x64) with a native Direct2D interface and key hold-duration support.

## Features

- **Auto Clicker Tab**
  - Configurable **Click Every** interval (`Hours`, `Mins`, `Secs`, `Ms`).
  - **Left** or **Right** mouse button selection.
  - Configurable **Click Amount** or **Infinite Clicking**.
  - High-resolution interruptible timing (`QueryPerformanceCounter` + `timeBeginPeriod(1)`) for instant start/stop.
- **Key Presser Tab**
  - Click-to-capture **Target Key** (letters, digits, function keys, Space, Enter, arrows, numpad, modifiers, and more).
  - Configurable **Press Every** interval (`Hours`, `Mins`, `Secs`, `Ms`).
  - **Hold Duration** (`Hours`, `Mins`, `Secs`, `Ms`) — holds the key down for the chosen duration before releasing (ideal for hold-to-interact prompts), with guaranteed key release if stopped mid-hold.
  - Configurable **Press Amount** or **Infinite Presses**.
  - Runs on an independent worker thread so Auto Clicker and Key Presser can run independently or simultaneously.
- **Modern Native Direct2D UI**
  - Custom Direct2D top bar with Windows 11 rounded corners and Per-Monitor DPI v2 scaling.
  - Cohesive **Light** and **Dark** themes with outline-only button feedback.
  - **Settings** window (toggles open/closed from the gear button) with customizable global **Clicker Hotkey** (`F6`) and **Key Presser Hotkey** (`F7`), **Always on Top**, **Dark Theme**, and **Data Folder** picker.
- **Portable Single-EXE Data Folder**
  - Zero external DLLs or runtimes — runs directly from a single `Pilot.exe`.
  - Saves `settings.ini` and `pilot.log` to `Desktop\Pilot` by default (changeable in **Settings → Data Folder**) and remembers your folder even if you move `Pilot.exe`.

## Quick Start

1. Download `Pilot-Portable.zip` from [Releases](https://github.com/pixelat3/pilot/releases).
2. Extract the archive.
3. Double-click `Pilot.exe`.

## Building from Source

### Cross-compiling for Windows x64 on Linux (MinGW-w64)

```bash
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=toolchain-mingw.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-win -j
```

### Running Unit Tests (Linux / macOS / Windows)

```bash
g++ -std=c++17 -Wall -Wextra -Wpedantic -O2 -Isrc tests/test_suite.cpp src/settings.cpp src/data_folder.cpp -o test_suite
./test_suite
```

## License

MIT License — see [LICENSE](LICENSE).

Made by **pixelat3**.

# Dark Reign Reconstruction

A C++ reconstruction of the *Dark Reign: The Future of War* and *Rise of the Shadowhand* (v1.4) engine powered by SDL2 and OpenGL / OpenGL ES 2.0. It runs natively on **Windows (x64)**, **Linux (x86_64 & ARM64)**, and **ARM64 Linux handhelds (PortMaster)** using assets from an owned copy of the official English **GOG v1.4** release.

| Main Menu | Gameplay | Display Settings |
| :---: | :---: | :---: |
| ![Dark Reign main menu](images/mainmenu.png) | ![Dark Reign gameplay](images/gameplay.png) | ![Dark Reign display settings](images/displaysettings.png) |

## Highlights

- **Faithful v1.4 Engine:** Preserves classic gameplay, campaigns, map editor, Smacker cutscenes, and music/SFX playback.
- **Modern Display & Scaling:** Resizable window and borderless fullscreen (`Alt+Enter`), dynamic gameplay resolution, and GPU pixel-art scaling filters (**2xSaI**, **2xBRZ**, **HQ4x**).
- **In-Game Settings Menu:** Unified **Gameplay**, **Audio**, and **Display** tabs persisted to `TACTICS.CFG`.
- **Cross-Platform Multiplayer:** Lockstep multiplayer verified across Windows, Linux, and ARM64 handhelds.
- **Handheld Ready:** Native PortMaster build with GLES 2.0 GPU palette rendering and gamepad/touch support.

---

### Enhanced Visuals

| Enhanced Visuals OFF | Enhanced Visuals ON |
| :---: | :---: |
| ![First Freedom Guard mission with original lighting](images/freedom-01-night-enhanced-off.png) | ![The same scene at night with a radar searchlight and vehicle headlights](images/freedom-01-night-enhanced-on.png) |

## Game Assets & Requirements

No commercial game assets, maps, audio, or original binaries are included in this repository. You need a legitimately owned copy of the official English **GOG v1.4** release of *Dark Reign + Expansion*.

- At startup, `dkreign-re` reads static data tables directly from the original `dkreign.exe` without executing it.
- Both official English GOG v1.4 executables (the packed original and GOG's updated executable) are supported.
- Running a standalone build requires `dkreign.exe`, `TACTICS.CFG`, `dark/`, `music/`, and optional `servers.dat` in the game directory (or `gamedata/` on Linux).

---

## Settings & Runtime Options

All user preferences are configured from **Game Settings** in the main menu and saved to `TACTICS.CFG`.

- **Display:** Choose **Resolution**, **Display Mode** (Windowed / Borderless / Fullscreen), **Screen**, **Scale**, and **Scaling Filter** (**OFF**, **2xSaI**, **2xBRZ**, **HQ4x**).
  - **Resolution** sets the window or fullscreen size. **Scale** enlarges units and the in-game interface within that size. At 1920×1080, `1x` shows a 1920×1080 game view and `2x` shows 960×540. Menus and movies still scale to fit from 640×480.
  - Pick a whole-number zoom (`1x`–`4x`, as space allows) or **Auto** for the largest that fits a 640×480 view. If the window shrinks, the game temporarily reduces zoom and restores your choice when it fits again.
  - On Windows and desktop Linux, hold **Ctrl** and drag a window edge or corner to scale the current view in whole steps (`1x`–`4x`). Linux snaps when the resize settles. In a match this keeps the same terrain visible. Menus snap to multiples of 640×480. Only sizes that fit the monitor are available. Release **Ctrl** to resize freely again.
  - **Enhanced Visuals** defaults to **OFF**. Turn it on for smoother motion, weather, vehicle tracks, water spray and combat lighting. Welding sparks and a rising sweep mark construction and upgrades. Medics, mechanics, boost units and freighters each have distinct effects.
  - With **Enhanced Visuals** on, arrows at the edge of the map view point to your forces taking fire offscreen. Pan to the hit to clear an arrow. A glint travels up the power bar, and bubbles rise through stored water. The white line marks demand. Yellow and red warn of power shortages.
  - Wind lifts sand and snow, leaves tumble from jungle trees and small ripples spread across open water. Shock Waves split the ground and throw up debris. Temporal Rift lightning can strike units and buildings caught in the vortex. When an HQ falls, a ball of energy rises from the ruins, stretches into a beam and expands into a fireball.
  - The desktop version adds shoreline foam, reflections and layered snowfall. At dusk, vehicle headlights and searchlights on your powered radar buildings come on. Both Imperium HQ searchlights follow their antennas through each upgrade. Amber docking lights turn cyan and pulse toward the exit while a factory builds a unit.
  - Pixel-art filters run on the GPU and apply only when upscaling (`2xBRZ` is omitted on PortMaster for performance).
  - Press `Alt+Enter` at any time to toggle borderless fullscreen.
  - CLI flags `--linear` and `--nearest` choose texture sampling when **Scaling Filter** is **OFF** (default: `--nearest`).
- **Gameplay:** Configure **Game Speed**, **Scroll Speed**, **Edge Scroll**, **Mouse Capture**, and **Run in Background**.
  - When **Mouse Capture** is enabled in windowed mode, middle-click temporarily releases the cursor; clicking inside the window recaptures it.
  - **Run in Background** keeps single-player matches running when the window loses focus (multiplayer always continues in the background to prevent disconnects).
- **Audio:** Independent **Sound Effects** and **Music** volume sliders.

## Building from Source

### Windows (x64)

**Prerequisites:** Desktop OpenGL 2.1+ driver, Python 3.11+, CMake 3.24+, Visual Studio 2022 (C++ tools & Windows SDK, or Ninja), and an owned GOG v1.4 installation.

```powershell
# Stage assets into runtime/future-of-war (original install is untouched) and build
py -3 -B tools/project.py setup --install 'C:\Games\Dark Reign' --target darkreign --parallel 1

# Run the reconstructed executable
py -3 -B tools/project.py run --mode native
```

To build a standalone release package in `artifacts/dist/darkreign/` (`dkreign-re.exe`, `README-RUN.txt`, `SHA256SUMS.txt`):

```powershell
py -3 -B tools/project.py package
```

### Linux (x86_64 & ARM64)

**Prerequisites:** OpenGL ES 2.0 driver, CMake 3.24+, Python 3.11+, and an owned GOG v1.4 installation.

Install build dependencies (Debian / Ubuntu):

```sh
sudo apt install build-essential cmake ninja-build pkg-config python3 git curl libsdl2-dev libsdl2-mixer-dev
```

Fetch pinned dependencies and build:

```sh
python3 -B tools/project.py deps
cmake -S . -B artifacts/build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build artifacts/build-linux --parallel
```

Stage game assets into `artifacts/build-linux/gamedata/` (either copy `dkreign.exe`, `TACTICS.CFG`, `dark/`, `music/`, and optional `servers.dat` manually, or use the staging helper) and run:

```sh
python3 -B ports/portmaster/stage_gog.py /path/to/gog-dark-reign artifacts/build-linux/gamedata
cd artifacts/build-linux
./dkreign-re
```

### PortMaster (ARM64 Handhelds)

Cross-compilation, packaging, and device documentation live in:

- [ports/portmaster/package/BUILD.md](ports/portmaster/package/BUILD.md)
- [ports/portmaster/README.md](ports/portmaster/README.md)

---

## Testing & Verification

**Windows:**

```powershell
ctest --test-dir artifacts/build -C Release --output-on-failure
py -3 -B -m unittest discover -s tests
```

**Linux:**

```sh
ctest --test-dir artifacts/build-linux --output-on-failure
```

For multiplayer diagnostics and the verified cross-platform matrix, see [docs/multiplayer-verification.md](docs/multiplayer-verification.md).

---

## Contributing

This project focuses on preserving the original *Dark Reign* v1.4 experience—bug fixes, portability improvements, and subtle quality-of-life additions are welcome, while major overhauls are out of scope (forks are always welcome). Please read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request.

## Credits

- **DragDay7** — project creator, direction, testing, and maintenance.
- Original *Dark Reign: The Future of War* created by Auran and published by Activision.

> Developed with AI assistance, with human direction, review, and testing.

## License & Legal Notice

The reconstruction code, build system, tests, and tooling in this repository are licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`); see [LICENSE](LICENSE). Third-party notices (including vendored `zlib 1.0.4`) are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

*Dark Reign: The Future of War* is a trademark of its respective owners (Activision / Auran). This is an independent preservation and reimplementation project and is not affiliated with or endorsed by Activision or Auran. No commercial game assets, maps, audio, middleware DLLs, original binaries, or extracted binary data tables are distributed in this repository; a legitimately owned copy of the official GOG Dark Reign v1.4 release is required.

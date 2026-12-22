# Dark Reign Reconstruction

Dark Reign Reconstruction is a C++ reconstruction of the *Dark Reign: The Future of War* (and *Rise of the Shadowhand* expansion) v1.4 engine using SDL2 and OpenGL. It targets the official English **GOG v1.4** release for game assets and supports desktop Windows, desktop Linux (x86_64 and aarch64), and ARM64 Linux handhelds (PortMaster).

| Main Menu | Gameplay | Display Settings |
| :---: | :---: | :---: |
| ![Dark Reign main menu](images/mainmenu.png) | ![Dark Reign gameplay](images/gameplay.png) | ![Dark Reign display settings](images/displaysettings.png) |

## Build and play (Windows)

**Prerequisites:** Python 3.11+, CMake 3.24+, Visual Studio 2022 with C++ tools and Windows SDK (or Ninja), and an owned official GOG installation of *Dark Reign + Expansion* (v1.4).

```powershell
py -3 -B tools/project.py setup --install 'C:\Games\Dark Reign' --target darkreign --parallel 1
py -3 -B tools/project.py run --mode native
```

Use `--install` to point to your GOG installation directory. Setup stages only the required game assets into `runtime/future-of-war` without modifying the original installation.

### Display & runtime options

Requires a desktop OpenGL 2.1+ driver.

- **Window & resolution:** Starts in a resizable 640×480 window by default (press `Alt+Enter` to toggle borderless fullscreen). Gameplay resolution follows the drawable size at the selected pixel scale. Menus and movies render at 640×480 and scale to fit (nearest-neighbor by default).
- **CLI flags:** `--linear` and `--nearest` select display sampling when Scaling Filter is OFF.
- **Mouse capture:** Toggle **Mouse Capture** in Game Settings → Gameplay and choose **Apply** to save it. When enabled in windowed mode, middle-click releases the pointer temporarily; clicking inside the window recaptures it.
- **Game Settings:** Gameplay has game speed, scroll speed, and mouse edge scrolling. Audio has separate Sound Effects and Music sliders; Music also controls the menu themes. Apply saves gameplay and audio preferences, plus any display changes made in the menu, to `TACTICS.CFG`. Resolution selects a client size in Windowed or Borderless mode and a detected display mode in Fullscreen. Increasing Scale (1×–4× gameplay zoom) also increases the resolution if the current size cannot fit the requested scale and a larger size is available. Applying a change to Scale, Resolution, or Screen centers a windowed or borderless window in the target display's work area.
- **Moving between monitors:** Select **Screen** in Game Settings → Display. To move the active window with the OS, use [`Win+Shift+Left/Right` on Windows](https://support.microsoft.com/en-us/accessibility/windows/keyboard-shortcuts-in-windows). Linux shortcuts depend on the desktop environment; [GNOME defaults to `Super+Shift+Left/Right`](https://github.com/GNOME/gsettings-desktop-schemas/blob/master/schemas/org.gnome.desktop.wm.keybindings.gschema.xml.in).
- **Scaling Filter:** Choose **OFF**, **2xSaI**, **2xBRZ**, or **HQ4x**. Filters apply only when upscaling. PortMaster omits **2xBRZ** for performance.

### Package

```powershell
py -3 -B tools/project.py package
```

Creates a standalone release package in `artifacts/dist/darkreign/` (`dkreign-re.exe`, `README-RUN.txt`, `SHA256SUMS.txt`).

## Build and play (Linux)

**Prerequisites:** An OpenGL ES 2.0 driver, CMake 3.24+, Python 3.11+, and an owned official English GOG v1.4 installation. Install the build dependencies on Debian or Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build pkg-config python3 git curl libsdl2-dev libsdl2-mixer-dev
```

From the repository root, fetch the pinned, patched dependencies, then build and test:

```sh
python3 -B tools/project.py deps
cmake -S . -B artifacts/build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build artifacts/build-linux --parallel
ctest --test-dir artifacts/build-linux --output-on-failure
```

Copy `dkreign.exe`, `TACTICS.CFG`, `LAYOUT.CFG`, `dark/`, `music/`, any `*.ldl` files, and optional `servers.dat` from the GOG installation into `artifacts/build-linux/gamedata/`. Alternatively, stage the files with:

```sh
python3 -B ports/portmaster/stage_gog.py /path/to/gog-dark-reign artifacts/build-linux/gamedata
cd artifacts/build-linux
./dkreign-re
```

Run `./dkreign-re` from its directory with either staging method. The first launch seeds writable `conf/` and creates `save/`. Construction Kit saves scenarios under `gamedata/dark/scenario/`. The default is a resizable 640×480 window; all [display flags listed above](#display--runtime-options) apply.

## PortMaster (ARM64 Linux)

For cross-compiling and packaging the ARM64 PortMaster build, see [ports/portmaster/package/BUILD.md](ports/portmaster/package/BUILD.md) and [ports/portmaster/README.md](ports/portmaster/README.md).

## Test

```powershell
ctest --test-dir artifacts/build -C Release --output-on-failure
py -3 -B -m unittest discover -s tests
```

For multiplayer diagnostics and the tested platform scope, see [Multiplayer verification](docs/multiplayer-verification.md).

## Contributing

This repository focuses on preserving the original *Dark Reign* v1.4 experience—bug fixes, portability improvements, and subtle QoL additions are welcome, while major overhauls are out of scope (though forks are always welcome). See [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request.

## Credits

- **DragDay7** — project creator, direction, testing, and maintenance.
- Original *Dark Reign: The Future of War* created by Auran and published by Activision.

> Developed with AI assistance, with human direction, review, and testing.

## License and legal notice

The original reconstruction code, build system, tests, and tooling in this repository are licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`); see [LICENSE](LICENSE). Third-party notices (including vendored `zlib 1.0.4`) are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

*Dark Reign: The Future of War* is a trademark of its respective owners (Activision / Auran). This is an independent preservation and reimplementation project and is not affiliated with or endorsed by Activision or Auran. No commercial game assets, maps, audio, middleware DLLs, original binaries, or extracted binary data tables are distributed in this repository; a legitimately owned copy of the official GOG Dark Reign v1.4 release is required.

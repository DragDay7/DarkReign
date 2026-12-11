# Dark Reign PortMaster development

This directory builds the native engine, diagnostics, and the unqualified
`darkreign.aarch64` game candidate. Never package a diagnostic as the game.
The private frontend test below uses the final install path only to exercise
the real frontend and PortMaster launcher.

## Build the native game candidate

On Ubuntu 22.04 aarch64 with real shared SDL2/SDL2_mixer development libraries
and desktop OpenGL headers:

```sh
cmake -S ports/portmaster -B artifacts/build-portmaster/engine \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-march=armv8-a -DCMAKE_CXX_FLAGS=-march=armv8-a \
  -DCMAKE_SKIP_RPATH=ON -DBUILD_TESTING=ON \
  -DDARKREIGN_PORTMASTER_SDL_PROBES=ON -DDARKREIGN_PORTMASTER_ENGINE_AUDIO=ON \
  -DDARKREIGN_PORTMASTER_SHELL_SERVICES=ON -DMEDIA_AUDIO_BACKEND=ON
cmake --build artifacts/build-portmaster/engine --parallel 2
```

For the private Zig candidate, use Zig 0.15.2 targeting
`aarch64-linux-gnu.2.35`, CMake and Ninja. From the extracted source tree,
set `ZIG`, `SDL2_INCLUDE`, `SDL2_LIBRARY`, `MIXER_INCLUDE` and `MIXER_LIBRARY`
to absolute paths. The verified build used SDL 2.32.10 and SDL_mixer 2.8.2
headers and AArch64 link inputs with the device SDL2 and SDL2_mixer SONAMEs.
These SDL inputs are build prerequisites, not bundled runtime libraries:

```sh
cmake -G Ninja -S ports/portmaster -B artifacts/portmaster/build-zig \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/ports/portmaster/cmake/zig-aarch64-probes.cmake" \
  -DDARKREIGN_ZIG="$ZIG" \
  -DDARKREIGN_PORTMASTER_SDL_PROBES=ON -DDARKREIGN_PORTMASTER_ENGINE_AUDIO=ON \
  -DDARKREIGN_PORTMASTER_SHELL_SERVICES=ON \
  -DDARKREIGN_PRESENT_SDL_INCLUDE="$SDL2_INCLUDE" -DDARKREIGN_PRESENT_SDL_LIBRARY="$SDL2_LIBRARY" \
  -DDARKREIGN_MIXER_INCLUDE="$MIXER_INCLUDE" -DDARKREIGN_MIXER_LIBRARY="$MIXER_LIBRARY" \
  -DLIBSMACKER_ARCHIVE="$PWD/third_party/libsmacker.tar.gz"
cmake --build artifacts/portmaster/build-zig --target darkreign-portmaster
```

Check `darkreign.aarch64` with `file` and `readelf -h -d --version-info`.
The Zig candidate is not qualified for packaging until the actual ELF and
its SONAME closure pass on all three devices. Never ship the SDL link fixtures.

## Private frontend display test

`native-frontend-display` runs the interactive stock shell, not missions or
Instant Action. `tests/deploy_frontend_display.py` installs it and the original
launcher at `ports/darkreign/darkreign.aarch64` and `ports/Dark Reign.sh` on the
three development handhelds. It sends the verified private GOG stage separately,
checks all hashes on each device and refuses an existing install or launcher.
No testing or release ZIP is produced. Launch **Dark Reign** from **Ports**;
check the startup movie, Main Menu and return to the frontend. Use stock Quit
or test the PortMaster Select+Start chord. The port's `log.txt` distinguishes
submitted menu frames from physical results, which the tester must observe.

## Private data

Use the English [Dark Reign + Expansion GOG release](https://www.gog.com/en/game/dark_reign_expansion).
The staging script reads the owned install and writes a separate tree. It
requires both editions, `MULTI/2bah`, and the original music tracks. It checks
all copied files against the allowlist and the original bytes. The executable
is opened as PE data only, never launched. The private stage is not a package
input.

```powershell
python -B ports/portmaster/stage_gog.py 'C:\Games\Dark Reign' artifacts/portmaster/private/gamedata
```

The C++ reader does not need the private stage, an extractor, Python, or
`src/re/core/dk_data.cpp` at build time. The optional runtime argument points it at a
staged `dkreign.exe`. See [data](data/) for the inventory and reader tests.

## Build the bounded probes

On aarch64 Linux, configure and build without the Windows project:

```sh
cmake -S ports/portmaster -B artifacts/portmaster/build -DCMAKE_BUILD_TYPE=Release
cmake --build artifacts/portmaster/build
ctest --test-dir artifacts/portmaster/build --output-on-failure
artifacts/portmaster/build/legacy-abi-probe artifacts/portmaster/private/gamedata/dkreign.exe
artifacts/portmaster/build/native-core-probe artifacts/portmaster/private/gamedata
```

Set `DARKREIGN_PORTMASTER_SDL_PROBES=ON` to build the SDL input and presenter
libraries and probes against the system SDL2 development package. Set
`DARKREIGN_PORTMASTER_ENGINE_AUDIO=ON` to also build actual `Sound_*` code
with the SDL2_mixer backend and its stock sound-path probe. For bounded Windows-host
cross builds, use Zig 0.15.2 with the CMake toolchain
`ports/portmaster/cmake/zig-aarch64-probes.cmake`, setting `DARKREIGN_ZIG` to
the full executable path. For the optional SDL targets set
`DARKREIGN_PRESENT_SDL_INCLUDE` and `DARKREIGN_PRESENT_SDL_LIBRARY` to SDL2
headers and a private link fixture with target SONAME `libSDL2-2.0.so.0`. The
fixture must not be copied to the game install. For sound cross builds also
set `DARKREIGN_MIXER_INCLUDE` and `DARKREIGN_MIXER_LIBRARY` to SDL2_mixer
headers and a private `libSDL2_mixer-2.0.so.0` link fixture. Probe targets remain
diagnostic only. Release version floors need to be rechecked using the actual
game and bundled libraries.

The SSH probe runner uses the existing trusted host keys and the
`HANDHELD_ROOT_PASSWORD` environment variable. Its private directory is
removed after the run. Attach only files needed for that check, never the
working port install, user settings or saves.

```sh
python3 -B ports/portmaster/run_device_probe.py rg353v \
  artifacts/portmaster/build-zig/legacy-abi-probe \
  --attach artifacts/portmaster/private/gamedata/dkreign.exe --arg dkreign.exe
```

Use `rg353vs` and `rgcubexx` for the other targets. The probe verifies a shared
slider layout and math path, native callback dispatch, an arena retaining
four-byte references and a shared TRAIL save-walker format. `native-core-probe`
links actual geometry, line of sight, IDs, random, CRC, clocks, Pack/PackMan
and SavePtr/SaveBlock code. It loads both stock pack configs and probes live
native callback dispatch and save-slot relocation with freshly allocated
blocks. `tests/cfile_restart_probe.sh` checks that the translated CFILE
service persists a disposable binary fixture across processes and refuses
replacing that file; it is not a playable campaign save. `native-sound-probe`
exercises original sound/cache/reserved-slot policy and device music without
a live game scene. The [graphics](graphics/README.md),
[media](media/README.md), and [package](package/BUILD.md) instructions cover
independent probes and staging rules.

`python -B ports/portmaster/tests/run_stock_shell_probe.py map` runs the
native map-view diagnostic on the three targets with private stock M01F and
FGX1 assets. It exercises the existing map cache, verifies the stock viewport
clip and pixel-aligned scrolling across the cache wrap, then submits both
views through the indexed GL presenter. This does not create a playable
scenario: full map initialization requires real unit and building definitions,
and the diagnostic has no units, HUD, simulation or world saves. It does not
replace the frontend test installed on the handhelds.

`python -B ports/portmaster/tests/run_definition_probes.py` runs the built ARM
definition fixtures against the private stock stage. They cover messages,
terrain and overlay effects, sprites, animations, explosions, damage, unit
and overlay definitions, and the building registry. The sound reload fixture
checks that borrowed stock speech and effects remain playable through the device
audio service after PackMan retires their archives. The shell-services map
fixture runs the scenario definition lookup with both editions. These checks
do not establish mission simulation.

For the RG353V M01F vertical slice, build the existing ARM targets and the
separate gameplay diagnostic:

```text
cmake --build artifacts/portmaster/build-zig --target native-frontend-display native-stock-shell-probe native-m01f-gameplay-probe
python -B ports/portmaster/tests/run_stock_shell_probe.py m01f-move --device rg353v
python -B ports/portmaster/tests/run_stock_shell_probe.py m01f-handoff --device rg353v --installed-data
python -B ports/portmaster/tests/run_m01f_gameplay_probe.py
python -B ports/portmaster/tests/run_m01f_gameplay_probe.py --structure
python -B ports/portmaster/tests/run_m01f_gameplay_probe.py --round-trip
```

The gameplay diagnostic verifies copied assets against the local private stage
and uses a private device directory, including its disposable save. It does
not replace the installed frontend, use player saves, or verify physical input.

## Integration gates

- Actual Linux modules use `dk_platform` with four-byte, byte-backed data
  references, typed native callbacks and separate opaque file handles. The
  rest of the engine still needs that migration, including its packed
  views, imports, save-file traversal and Tactics start/mission loop. The
  working Windows target and its assertions are not a Linux compatibility layer.
- The input adapter emits logical position, held button edges, separate UI
  actions and gated right-stick intent. `game_input` routes pointer edges to
  translated mouse/event queues. The handheld IGI path suppresses stock
  mouse-edge scrolling and provides separate pan, pause and tab entry points;
  these still need wiring through the actual Linux gameplay owner.
- Campaign focus must traverse the current REDWIN tree and clip/route through
  its actual `redwinFindWindow`/`redwinSendMsg` rules. `SBOX`/`LIST` scroll
  state and selected row are distinct; `0x50` changes the list's scroll, not
  its semantic selection. Preserve modal scope. Instant Action's live desktop
  now has a controller focus bridge tested in its Win32 fixture; the ARM game
  sink does not yet invoke it. In the HUD, check active hit,
  enabled state and per-button availability; use `IGI_ChangeMfdMode` and do
  not bypass the solo Comms guard. Keyboard group assignments alone do not
  establish visible HUD targets.
- The Menu MFD's `SliderView` separately stores `value` and `offset`:
  round-tripping through the mouse position can change the saved logical
  value. Snapshot both for controller edits and restore the bound audio
  value directly on cancel. Instant Action's `ScrollBoxAddVerticalSlider`
  attaches to owner fields rather than private slider values. For
  `TIScrollDropDown`, the desktop bridge distinguishes the preview row from
  the committed item and is tested for rollback, pointer takeover and owner
  teardown. This does not qualify the separate HUD and shell widgets.
- Private qualification needs the actual game with a real gameplay screenshot
  and eligible dependency outputs, not a successful diagnostic. No output
  ZIP currently exists.

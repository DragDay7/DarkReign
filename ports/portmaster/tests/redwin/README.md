# Focused REDWIN controller checks

Both fixtures use the production REDWIN window procedures. Neither launches the
retail executable, reads GOG data, or exercises a campaign.

Run the Win32 test from the repository root:

```powershell
cmake -S ports/portmaster/tests/redwin -B artifacts/portmaster/redwin-controller -G "Visual Studio 17 2022" -A Win32
cmake --build artifacts/portmaster/redwin-controller --config Release
ctest --test-dir artifacts/portmaster/redwin-controller -C Release --output-on-failure
```

The AArch64 fixture links the actual engine arena and input queues with a test-only
empty startup image and display services. Build with Zig 0.15.2 on `PATH`:

```sh
mkdir -p artifacts/portmaster/redwin-controller
zig c++ -target aarch64-linux-gnu.2.35 -std=c++20 -O2 -DDARKREIGN_PORTMASTER \
  -I src/re -I ports/portmaster/runtime -I ports/portmaster/data \
  ports/portmaster/tests/redwin/redwin_arm_test.cpp \
  src/re/ui/shell_redwin.cpp src/re/sim/event.cpp src/re/platform/mouse.cpp src/re/platform/key.cpp \
  ports/portmaster/runtime/engine_platform.cpp ports/portmaster/runtime/legacy_address.cpp \
  ports/portmaster/runtime/asset_path.cpp \
  -o artifacts/portmaster/redwin-controller/redwin-fixture.aarch64
python3 -B ports/portmaster/run_device_probe.py rg353v \
  artifacts/portmaster/redwin-controller/redwin-fixture.aarch64 --timeout 8
```

The ARM check drives two completed taps in one pump after deliberately moving the
final cursor position elsewhere. It also verifies checkpoint ordering, a button
cancel without release, and no click through to the next dialog. It does not
replace verification in the playable game through normal PortMaster launch.

## Stock Smacker adapter fixture

`redsmk_arm_test.cpp` uses production REDSMK, REDWIN, asset lookup, libsmacker,
and the device SDL2_mixer. It substitutes only the startup image, indexed
display and input pump driver for this test. It does not certify the actual
display, controller or audible output. The owned GOG files are private test
inputs; never embed them in the fixture or copy them into a shipping package.

With the private media build inputs already under `artifacts/portmaster/media`,
build on Windows using PowerShell:

```powershell
$media = 'artifacts/portmaster/media'
$env:ZIG_GLOBAL_CACHE_DIR = (Join-Path (Get-Location) "$media/zig-cache")
zig c++ -target aarch64-linux-gnu.2.35 -std=c++20 -O2 -fsigned-char `
  -DDARKREIGN_PORTMASTER -DDARKREIGN_PORTMASTER_MOVIES `
  -I src/re -I ports/portmaster/runtime -I ports/portmaster/data -I ports/portmaster/media `
  -I "$media/SDL2-2.32.10/include" -I "$media/SDL2_mixer-2.8.2/include" `
  -I "$media/aarch64/libsmacker-76094fb9c8e98bd5fac982c504e8d9aeff3ece01" `
  ports/portmaster/tests/redwin/redsmk_arm_test.cpp `
  src/re/ui/shell_redsmk.cpp src/re/ui/shell_redwin.cpp src/re/sim/event.cpp src/re/platform/mouse.cpp src/re/platform/key.cpp `
  ports/portmaster/runtime/engine_platform.cpp ports/portmaster/runtime/legacy_address.cpp `
  ports/portmaster/runtime/asset_path.cpp ports/portmaster/media/movie_backend.cpp `
  ports/portmaster/media/audio_backend.cpp "$media/aarch64/libsmacker.so.1" `
  "$media/link-fixtures/rg353v/libSDL2-2.0.so.0" "$media/link-fixtures/rg353v/libSDL2_mixer-2.0.so.0" `
  '-Wl,-rpath,$ORIGIN' -o "$media/aarch64/redsmk-fixture.aarch64"
python -B ports/portmaster/run_device_probe.py rg353vs "$media/aarch64/redsmk-fixture.aarch64" `
  --attach "$media/aarch64/libsmacker.so.1" `
  --attach 'C:\Games\Dark Reign\dark\shell\BRIEF_F.SMK' `
  --attach 'C:\Games\Dark Reign\dark\movies\HELLO.SMK' --timeout 14
```

The runner uses the handheld's system SDL2 and SDL2_mixer. The local SDL
libraries above are used for linking only, not transferred. `SEGUE.SMK` is
not exercised or substituted by this fixture.

## SDL shell input sink fixture

This test sends synthetic SDL events through the production `GameInput` and
REDWIN. It uses a synthetic window ID, no display driver, no retail files,
and a test-only REDSMK ownership boundary. It checks ordered button/key delivery,
native focus, nested movie input gating, pointer cancellation, and sticky SDL
quit. It does not qualify a physical controller, real video, or gameplay.

```powershell
$media = 'artifacts/portmaster/media'
$out = 'artifacts/portmaster/redwin-controller/shell-input-fixture.aarch64'
$env:ZIG_GLOBAL_CACHE_DIR = (Join-Path (Get-Location) "$media/zig-cache")
zig c++ -target aarch64-linux-gnu.2.35 -std=c++20 -O2 `
  -DDARKREIGN_PORTMASTER -DDARKREIGN_PORTMASTER_MOVIES `
  -I src/re -I ports/portmaster/runtime -I ports/portmaster/data -I "$media/SDL2-2.32.10/include" `
  ports/portmaster/tests/redwin/shell_input_arm_test.cpp `
  ports/portmaster/runtime/shell_input.cpp ports/portmaster/runtime/game_input.cpp `
  ports/portmaster/runtime/sdl_input.cpp ports/portmaster/runtime/handheld_input.cpp `
  src/re/ui/shell_redwin.cpp src/re/sim/event.cpp src/re/platform/mouse.cpp src/re/platform/key.cpp `
  ports/portmaster/runtime/engine_platform.cpp ports/portmaster/runtime/legacy_address.cpp `
  ports/portmaster/runtime/asset_path.cpp "$media/link-fixtures/rg353v/libSDL2-2.0.so.0" -o $out
python -B ports/portmaster/run_device_probe.py rg353vs $out --timeout 10
```

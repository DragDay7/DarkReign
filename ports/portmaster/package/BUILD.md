# Dark Reign PortMaster build

Run from the repository root. See the repository build instructions for the
initial dependency fetch. The engine is built in Release for ARM64 with Zig
0.15.2 (`aarch64-linux-gnu.2.35`). Use target SDL2 and SDL2_mixer runtime
libraries as link inputs; do not put them in the ZIP.

```powershell
cmake -S . -B artifacts/portmaster/build-zig -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_TOOLCHAIN_FILE=ports/portmaster/cmake/zig-aarch64.cmake `
  "-DDARKREIGN_ZIG=$zig" `
  "-DDARKREIGN_SDL2_INCLUDE=$sdl/include" "-DDARKREIGN_SDL2_LIBRARY=$sdlLib" `
  "-DDARKREIGN_SDL2_MIXER_INCLUDE=$mixerInclude" "-DDARKREIGN_SDL2_MIXER_LIBRARY=$mixerLib"
cmake --build artifacts/portmaster/build-zig --target darkreign-portmaster darkreign-libsmacker darkreign-anet
```

`$zig` is the Zig executable; `$sdl` is the checked-out SDL2 source
directory. `$sdlLib` and `$mixerLib` are absolute paths to the target shared
libraries. `$mixerInclude` is the SDL2_mixer header directory. Use the
libsmacker sources pinned and patched by `tools/project.py` and the patched ANet
sources in `src/re/third_party/anet/`. The
package must install both shared objects under their SONAMEs, `libsmacker.so.1`
and `libanet.so.1`, as regular files so they can be replaced independently.
Provide those binaries to the assembler as `libs.aarch64/libsmacker.so` and
`libs.aarch64/libanet.so`; it writes the audited SONAMEs into the ZIP.

## OmniOSK

Use the SDL2 source revision `623739fe614cd45734823ab2362ce07bd33beef0`
from `Cebion/OmniOSK`. This revision includes the pinned Dear ImGui source
tree. Build without evdev, in-process test fixtures, or the SDL 1.2 bridge.
The GLES headers are compile inputs only; no GL or EGL shared library is
linked or shipped.

```powershell
git clone --branch sdl2 https://github.com/Cebion/OmniOSK.git artifacts/portmaster/omni-source
git -C artifacts/portmaster/omni-source checkout --detach 623739fe614cd45734823ab2362ce07bd33beef0
$src = (Resolve-Path artifacts/portmaster/omni-source).Path
$obj = (New-Item -ItemType Directory -Force artifacts/portmaster/omni-build).FullName
$target = @('-target', 'aarch64-linux-gnu.2.35')
$common = $target + @('-O2', '-fPIC', '-D_GNU_SOURCE', '-DIMGUI_IMPL_OPENGL_ES2',
  '-DIMGUI_IMPL_OPENGL_LOADER_CUSTOM', "-I$sdl/include", '-isystem', "$sdl/src/video/khronos",
  '-iquote', "$src/src", '-iquote', "$src/third_party/imgui", '-iquote', "$src/third_party/imgui/backends")
$backend = "$src/third_party/imgui/backends/imgui_impl_opengl3.cpp"
$dispatch = "$obj/omni-gles-dispatch.h"
$symbols = [regex]::Matches([IO.File]::ReadAllText($backend), '\bgl[A-Z]\w*(?=\s*\()') |
    ForEach-Object Value | Sort-Object -Unique -CaseSensitive
@('#include <SDL.h>', '#include <GLES2/gl2.h>') + @(
    $symbols | ForEach-Object {
        '#define {0} reinterpret_cast<decltype(&::{0})>(SDL_GL_GetProcAddress("{0}"))' -f $_
    }
) | Set-Content -Encoding ascii $dispatch
$objects = @()
foreach ($file in @('config','charset','osk_model','diagnostics','symbols','runtime','preload',
    'input_sdl','generated_events','gl_loader')) {
    $objects += "$obj/$file.o"
    & $zig cc @common -std=gnu11 -c "$src/src/$file.c" -o "$obj/$file.o"
    if ($LASTEXITCODE) { throw "OmniOSK compilation failed: $file" }
}
foreach ($file in @('src/imgui_bridge','src/osk_view','src/render_gl','src/render_sdlrenderer',
    'third_party/imgui/imgui','third_party/imgui/imgui_draw','third_party/imgui/imgui_tables',
    'third_party/imgui/imgui_widgets','third_party/imgui/backends/imgui_impl_sdl2',
    'third_party/imgui/backends/imgui_impl_opengl3','third_party/imgui/backends/imgui_impl_sdlrenderer2')) {
    $output = "$obj/$([IO.Path]::GetFileName($file)).o"
    $objects += $output
    $backendFlags = @()
    if ("$src/$file.cpp" -eq $backend) { $backendFlags = @('-include', $dispatch) }
    & $zig c++ @common @backendFlags -std=gnu++11 -c "$src/$file.cpp" -o $output
    if ($LASTEXITCODE) { throw "OmniOSK compilation failed: $file" }
}
& $zig c++ @target -shared -pthread -ldl '-Wl,-soname,libomni_osk.so,-z,defs,--strip-debug' @objects $sdlLib -o "$obj/libomni_osk.so"
if ($LASTEXITCODE) { throw 'OmniOSK link failed' }
```

Omitting the `OMNI_SDL12_BRIDGE` and `OMNI_HAVE_EVDEV` definitions and their
sources is equivalent to `-DOMNI_SDL12_BRIDGE=OFF -DOMNI_BUILD_EVDEV=OFF` in
upstream CMake. `-iquote` prevents ImGui's `VERSION` file from shadowing the
C++ `<version>` header on a case-insensitive Windows filesystem.
Dear ImGui's GLES2 branch uses GLES prototypes even with the custom loader
flag. The generated header binds its GLES calls through SDL for the current
context; no files in the pinned source tree are modified. `-z defs` rejects
unresolved imports at build time.

## Package

Use real gameplay captures and keep privately staged GOG files separate from
the package inputs. Build the testing ZIP with its canonical filename:

```powershell
python -B ports/portmaster/package/assemble.py --layout testing `
  --inputs artifacts/portmaster/package-inputs
```

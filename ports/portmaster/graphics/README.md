# PortMaster OpenGL presenter probe

The `darkreign-portmaster-video` library builds the engine's `video.cpp` and
`video_gl.cpp`. SDL selects the window backend and resolves desktop GL
functions from its selected provider. It links to shared SDL2, not to GL,
EGL or GLES. `darkreign-present-probe` uses a synthetic 640×480 frame and
does not start the game.

## Engine integration

Link `darkreign-portmaster-video`. On the SDL owner thread call
`Video_CreateWindow` and then `Video_Init(window, 640, 480, 8, 1)`. Existing
`Video_LockOffScreen`, `Video_BlitOffScreen`, `Video_FlipPages` and palette
calls use the shared indexed framebuffer pipeline. Shutdown calls
`Video_Close` to release the frame and `Video_DestroyWindow` to release the
context and SDL video reference. For a startup error, retrieve
`Video_LastPresentationError` and return a launcher-visible failure.

Keep the single SDL event pump in the input service. Pass unhandled
window events to `Video_HandleWindowEvent`; the video service does not
poll, wait for, or remove SDL events. Use `Video_ClientToLogical` inside
the input projection callback and propagate `nullopt` for bars and
out-of-window coordinates. Call `Video_ServicePendingPresent` on the
owner thread if any writer presents off-thread.

Native pointers and framebuffer state are owned by the video module on
Linux, never stored in four-byte legacy slots. Route brightness settings
through the video accessor rather than VA `0x0074F16E`. To use `Video_x2`,
pass the audited movie rectangles through `Video_SetMovieScaleRects`
after loading game data. Linux does not read the PE or legacy data arena
from inside video.

## Build and run

On Linux with the SDL2 development package:

```sh
cmake -S ports/portmaster/graphics -B artifacts/portmaster/graphics/build -DCMAKE_BUILD_TYPE=Release
cmake --build artifacts/portmaster/graphics/build
ctest --test-dir artifacts/portmaster/graphics/build --output-on-failure
```

The CTests check viewport and pointer geometry, indexed/RGB565 pixel
conversion, startup refusal and SDL event ownership. Neither opens a GL
window. Run `darkreign-video-runtime-probe --window` for the production
video API's GL lifecycle (not a substitute for the separate readback
probe). Use the repository's `zig-aarch64-probes.cmake` toolchain for an
aarch64 diagnostic cross-build when needed. Configure with
`DARKREIGN_PRESENT_SDL_INCLUDE` and `DARKREIGN_PRESENT_SDL_LIBRARY` pointing
to SDL2 headers and a private device SDL2 link fixture. Do not ship or
attach that fixture; the probe must run with device SDL2.

```sh
python3 -B ports/portmaster/run_device_probe.py rg353v \
  artifacts/portmaster/graphics/build/darkreign-present-probe \
  --selector ROCKNIX --attach artifacts/portmaster/graphics/gl4es.aarch64 \
  --arg=--bind-selector-wrapper --timeout 20
```

Use `rg353vs --selector default` or `rgcubexx --selector knulli` in place of
the corresponding device and selector arguments. For a geometry-only device
run, use `--arg=--geometry-only` and omit the selector and attachment.
`--bind-selector-wrapper` reproduces the reference's guarded
`SDL_VIDEO_GL_DRIVER` and `SDL_VIDEO_EGL_DRIVER` settings only when the
selector added this diagnostic's wrapper directory to `LD_LIBRARY_PATH`.
It does not force an SDL video driver or override the selected renderer.

A successful render run logs SDL backend, GL vendor, renderer, version,
function provider, drawable, and viewport. Before each swap it checks
all four corners, the nearest-filter boundary, any black bars, palette
updates and a moved marker. This is framebuffer evidence, not physical
screen observation or proof that the game presents its own frame.

## Early hardware result

The aarch64 probe passed geometry on all three handhelds. The GL4ES 1.1.6
pair from the locally installed Citadel port was used only as a private
diagnostic fixture, not as release input. The selector runs did not reach
readback or swap:

- **RG353V / ROCKNIX:** SDL chose `offscreen`; window creation failed
  because `eglQueryDevicesEXT` was missing. The selector also reported that
  `/usr/lib/libGL.so.1` was too short for `glxinfo`.
- **RG353VS / AmberELEC:** SDL chose `KMSDRM`; window creation failed with
  `Can't window GBM/EGL surfaces on window creation.`
- **RGCUBEXX / Knulli:** SDL chose `mali`; without guarded SDL wrapper paths
  it did not resolve `glDrawBuffer`. With the guarded paths GL4ES initialized,
  but SDL reported `mali-fbdev: Can't create EGL window surface`.

The pinned v1.1.6 pair was additionally tested by sourcing each selector
from the private probe directory and replaying only the display-related
environment of the running frontend (`DISPLAY`, `WAYLAND_DISPLAY`,
`XDG_RUNTIME_DIR`, `SDL_VIDEODRIVER`, `LD_LIBRARY_PATH` when present).
This was not a normal frontend launch:

- **RG353V:** the frontend uses `wayland`, not SSH's `offscreen`; Sway holds
  DRM master. In the replay SDL chose `wayland` and the pinned GL4ES banner
  appeared, but the process did not reach a usable context.
- **RG353VS:** the active frontend was DRM master, as shown by the kernel's
  DRM client table. Replaying its library path still produced the same
  SDL `KMSDRM` window-creation failure with the pinned pair.
- **RGCUBEXX:** the active frontend held `/dev/fb0`; replaying its
  `XDG_RUNTIME_DIR=/var/run` still produced the same Mali EGL window-surface
  failure with the pinned pair. An open framebuffer descriptor alone does
  not establish exclusive access.

No firmware or frontend processes were modified. A normal launch of a
port-owned diagnostic is still required to observe the handoff before
counting GL4ES or any handheld display as verified.

The [pinned diagnostic build](GL4ES_DIAGNOSTIC.md) produced matching
`libGL.so.1` and `libEGL.so.1` SONAMEs. The pair was then tested over SSH
with each device's selector and the display environment inherited from its
running frontend:

- RG353V: GL4ES initialized on Wayland and then exited with signal 11 before readback.
- RG353VS: GL4ES initialized on KMSDRM, but SDL failed to create the GBM/EGL surface.
- RGCUBEXX: GL4ES initialized in framebuffer mode, but SDL reported `mali-fbdev: Can't create EGL window surface`.

This environment-only reproduction is not the normal frontend display
handoff. None of the pinned-pair runs reached the presenter checks or
swapped a frame. Do not infer a working renderer from the GL4ES banner.

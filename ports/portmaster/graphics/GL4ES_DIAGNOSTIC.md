# Pinned GL4ES cross-build

Use the native release build in [the package recipe](../package/BUILD.md) when
available. This equivalent diagnostic build uses Zig 0.15.2 on Windows with
`aarch64-linux-gnu.2.35`; it neither installs tools globally nor writes to a
handheld. It does not qualify framebuffer rendering.

Use a clean checkout of [ptitSeb/gl4es](https://github.com/ptitSeb/gl4es), tag
`v1.1.6`, commit `c9895df34cd466c23bc60c2bd3db3d87e98fcbe7`. The commit archive
from `https://codeload.github.com/ptitSeb/gl4es/tar.gz/<commit>` must match
SHA-256 `7a5b3a3383ab0e615b664e125600d61c741a3f8f872ed200da807a3c6aecc53f`.
The upstream MIT `LICENSE` must be carried verbatim; its SHA-256 is
`69a3049c77abd88658f6ad7cf6a5b6ceb5cf03b80e60f7c4657d90322cfab7bd`.
Preserve the notices in the corresponding source. For binary redistribution,
review the additional notices in compiled code, including `src/gl/decompress.c`,
`src/gl/math/matheval.c`, and `include/khash.h`; the root MIT text does not
name those authors.

Prepare a private sysroot by extracting the official Ubuntu Jammy arm64
`libdrm-dev` and `libdrm2` (2.4.110-1ubuntu1), `libgbm-dev` and `libgbm1`
(22.0.1-1ubuntu2), and `libegl-dev`, `libegl1`, `libgles-dev`, and `libgles2`
(1.4.0-1). Check the packages against the official Jammy package index before
extraction. Retain the headers, pkg-config metadata, and matching development
linker names; systems without symlink support can flatten those linker names
to regular files from the same packages. These are build inputs, not files
to redistribute with the port. Use native Windows pkgconf on the host.

From the repository root in PowerShell, with the checkout, private sysroot,
and pkgconf set up at the paths below:

```powershell
$repo = (Get-Location).Path.Replace('\', '/')
$work = "$repo/artifacts/portmaster/graphics"
$source = "$work/gl4es-source"
$pin = 'c9895df34cd466c23bc60c2bd3db3d87e98fcbe7'
if ((git -C $source rev-parse HEAD) -ne $pin -or (git -C $source status --porcelain)) {
    throw 'GL4ES source is not the pristine pinned revision'
}
$env:SOURCE_DATE_EPOCH = (git -C $source show -s --format=%ct HEAD)
$env:ZIG_GLOBAL_CACHE_DIR = "$work/zig-cache"
$env:ZIG_LOCAL_CACHE_DIR = "$work/zig-cache/local"
$env:PKG_CONFIG_SYSROOT_DIR = "$work/gl4es-sysroot"
$env:PKG_CONFIG_LIBDIR = "$env:PKG_CONFIG_SYSROOT_DIR/usr/lib/aarch64-linux-gnu/pkgconfig"
Remove-Item Env:PKG_CONFIG_PATH -ErrorAction SilentlyContinue

cmake -S $source -B "$work/gl4es-cmake" -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=$repo/ports/portmaster/cmake/zig-aarch64-probes.cmake" `
    "-DDARKREIGN_ZIG=$repo/artifacts/portmaster/toolchain/zig-x86_64-windows-0.15.2/zig.exe" `
    "-DCMAKE_PROJECT_gl4es_INCLUDE=$repo/ports/portmaster/graphics/gl4es-zig-options.cmake" `
    "-DPKG_CONFIG_EXECUTABLE=$work/gl4es-host/mingw64/bin/pkg-config.exe" `
    '-DPKG_CONFIG_ARGN=--dont-define-prefix' '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
    '-DCMAKE_C_FLAGS=-mcpu=generic -Wno-date-time' -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_SKIP_RPATH=ON -DNOX11=ON -DGLX_STUBS=ON -DEGL_WRAPPER=ON -DGBM=ON -DUSE_CCACHE=OFF
if ($LASTEXITCODE -ne 0) { throw 'GL4ES configuration failed' }
cmake --build "$work/gl4es-cmake" --parallel 6
if ($LASTEXITCODE -ne 0) { throw 'GL4ES build failed' }
```

The Windows `--dont-define-prefix` option keeps the package paths relative to
the private sysroot; generic aarch64 is Zig's equivalent of the GNU ARMv8-A
setting. `SOURCE_DATE_EPOCH` fixes the upstream banner's build timestamp.
The CMake include only demotes two Clang 20 errors for the unmodified GLX
stub translation unit; the diagnostics remain visible.

The library outputs are `gl4es-source/lib/libGL.so.1` and
`gl4es-source/lib/libEGL.so.1`, not any older diagnostic wrapper directory.
Check `file`, `readelf -h -d --version-info --wide`, and `Get-FileHash
-Algorithm SHA256` on the real output files. Both must be aarch64 shared
objects with the matching SONAMEs and no RPATH. The EGL wrapper must have
`DT_NEEDED: libGL.so.1`.

The pinned source still warns about a missing return in
`src/glx/gbm.c:CreateGBMWindow` and a pointer-width mismatch in
`src/egl/egl.c:gl4es_eglGetPlatformDisplay`. Neither was patched or exercised
by this build check. These warnings need runtime/compatibility review
before qualification.

## Patched diagnostic pair

Build a separate copy of the same pinned checkout. Apply these patches in
order from `ports/portmaster/graphics` after checking that each applies to
the pinned tree:

1. `gl4es-egl-config.patch`: translate the desktop bit in `EGL_RENDERABLE_TYPE`
   and `EGL_CONFORMANT` to the GLES backend bit, using a bounded copy of the
   `EGLint` attribute list. Preserve `EGL_DONT_CARE`, unrelated properties,
   other bits and null lists. Advertise desktop GL only for configurations
   that support the backend profile.
2. `gl4es-egl-proc.patch`: pass otherwise unhandled `egl*` lookup requests to
   vendor EGL, without redirecting any wrapped EGL or desktop GL function.
   A vendor that lacks `eglQueryDevicesEXT` still cannot use SDL offscreen's
   device-enumeration path.
3. `gl4es-double-buffer-query.patch`: make the Boolean `GL_DOUBLEBUFFER`
   query use the same value as the existing GL4ES integer query rather
   than forwarding a desktop-only pname to GLES.

Use the same build settings and point `--attach` at a private directory
named `gl4es.aarch64` containing just the pair from this build. Do not mix
one patched library with an unpatched library. The package recipe and its
corresponding-source notices must include any patches used in a release.

The unchanged desktop GL readback succeeded for both frames on Knulli
(Mali SDL backend, 720×720 drawable, 720×540 viewport at y=90) and
AmberELEC (KMSDRM, 640×480). On ROCKNIX, using the live frontend's Wayland
environment and its normal selector also gave 640×480 two-frame readback
and swap. All three explicitly reported that `glGetString` resolved from
the patched GL4ES library. Knulli also passed the Linux video API lifecycle
probe. These were private SSH diagnostics, not a normal PortMaster launch
or physical screen observation.

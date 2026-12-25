# Third-Party Notices and Legal Disclaimer

## Trademark and Asset Notice

*Dark Reign: The Future of War* and related names, trademarks, artwork, maps,
audio, video, and commercial middleware are the property of their respective
owners (including Activision and Auran). This project is an independent
reverse-engineering and preservation effort and is not affiliated with,
endorsed by, or supported by Activision or Auran.

This repository does **not** distribute commercial game assets, maps, audio,
middleware DLLs, the original `dkreign.exe` binary, or data extracted from
`dkreign.exe`. Running the reconstruction requires your own legitimate copy
of *Dark Reign* v1.4 (for example, the GOG release). The reconstruction reads
the original executable and game assets at runtime; it does not run the
original executable.

---

## Bundled Third-Party Software

### Pixel-art shaders (`src/re/platform/video_gl_filters.cpp`)

- **2xSaI:** Derek Liauw Kie Fa's decision rules, adapted from
  [VisualBoyAdvance-M v2.1.11](https://github.com/visualboyadvance-m/visualboyadvance-m/blob/ddc93ec6e1d2a22c3b3f09ca5702bf9fcff37e12/src/components/filters/internal/2xSaI.cpp)
  (GPL-2.0-or-later).
- **2xBRZ:** Zenju's directional and blend rules from xBRZ 1.8, via the
  [xbrzscale mirror](https://github.com/atheros/xbrzscale/tree/a2d8dce723e8fab548bf8460b46eeebfc64abca6/xbrz)
  (GPL-3.0).
- **HQ4x:** Copyright © Maxim Stepin, Cameron Zemek, and contributors. The
  [hqx `a1c7d41` decision table](https://github.com/grom358/hqx/tree/a1c7d415f4bb7b947c4c2e47faf220b0148f4bac)
  is encoded as a GPU rules texture. The upstream table is
  [LGPL-2.1-or-later](docs/licenses/hqx-LGPL-2.1.txt).

### OpenLibm v0.8.5 binary64 subset (`src/re/third_party/openlibm/`)

Adapted from JuliaMath/openlibm commit `db24332879c320606c37f77fea165e6ecb49153c`.
The selected Sun Microsystems FDLIBM kernels retain their copyright and
permission notices. See the [complete upstream license](src/re/third_party/openlibm/LICENSE.md)
and [source provenance](src/re/third_party/openlibm/ORIGIN.md).

### zlib 1.0.4 (`src/re/third_party/zlib-1.0.4/`)

Licensed under the zlib License:

```text
Copyright (C) 1995-1996 Jean-loup Gailly and Mark Adler

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

---

## External Build & Runtime Dependencies (Fetched Locally, Not Bundled)

- **Microsoft Detours 4.0.1** (fetched by `tools/project.py` for the comparison
  harness) — MIT License. Copyright (c) Microsoft Corporation.
- **SDL2 (`release-2.32.10`)** (fetched by `tools/project.py` and statically
  linked) — [zlib License](https://github.com/libsdl-org/SDL/blob/release-2.32.10/LICENSE.txt).
  DarkReign applies `tools/patches/sdl2-disable-windows-d3d-loaders.patch`
  locally so Windows adapter queries cannot load D3D9 or DXGI when their
  corresponding SDL renderers are disabled.
- **SDL2_mixer (`release-2.8.1`)** (statically linked for WAV and Ogg Vorbis) —
  [zlib License](https://github.com/libsdl-org/SDL_mixer/blob/release-2.8.1/LICENSE.txt).
  Its built-in Ogg backend uses `stb_vorbis`; see the license at the end of
  `src/codecs/stb_vorbis/stb_vorbis.h` in the pinned source.
- **libsmacker (`76094fb9c8e98bd5fac982c504e8d9aeff3ece01`)** (statically linked) —
  [LGPL 2.1](https://github.com/greg-kennedy/libsmacker/blob/76094fb9c8e98bd5fac982c504e8d9aeff3ece01/COPYING).
  `tools/patches/libsmacker-bounded-records.patch` is applied locally. The
  local test package does not provide the source and relinking materials
  required to redistribute a statically linked build.
- **ANet 0.10** (Activision / Dan Kegel) — [LGPL 2.1 or later](src/re/third_party/anet/LICENSE).
  The required sources are vendored in `src/re/third_party/anet/` with the
  DarkReignRE `portmaster-mp v3` changes applied (see commit `04b683a7`).
  Windows and desktop Linux link ANet statically; PortMaster uses a replaceable
  shared library. Redistribution must satisfy the applicable LGPL source and
  relinking requirements.
- **cnc-ddraw** (fetched by `tools/project.py deploy` for Windows Sandbox
  baseline and hybrid display compatibility) — zlib / MIT License.

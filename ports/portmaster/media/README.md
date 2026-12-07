# PortMaster media probes (P05/P06)

These independent programs do not start the game, modify the GOG installation,
dump decoded media, or package any game assets. All media inputs stay in the
user-owned installation or privately staged data. Keep builds and log output
under `artifacts/portmaster/media/`; do not ship the probes or their logs.

## Linux ARM build and run

In the PortMaster aarch64 build environment, use a C99 compiler, CMake ≥3.18,
Git to apply the decoder patch, `pkg-config`, shared SDL2 and SDL2_mixer
development interfaces, and Python 3 for the SMK sweep. SDL2_mixer needs
Vorbis support at runtime. The target uses the device's SDL2/SDL2_mixer, not
a bundled replacement.

```sh
out=artifacts/portmaster/media
cmake -S ports/portmaster/media -B "$out/aarch64" -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/aarch64" --parallel 2
file "$out/aarch64/smk_probe" "$out/aarch64/libsmacker.so.1" "$out/aarch64/mixer_probe"
readelf -h -d --version-info "$out/aarch64/smk_probe" \
    "$out/aarch64/libsmacker.so.1" "$out/aarch64/mixer_probe"
```

Use `-DMEDIA_MIXER=OFF` or `-DMEDIA_SMK=OFF` for a single probe. An offline
configure accepts `-DLIBSMACKER_ARCHIVE=/path/to/pinned.tar.gz`; the archive
still has to match the pinned SHA-256.

On the device, point `$probe_dir` to the private build output with
`libsmacker.so.1` adjacent to `smk_probe` and `$game_root` to privately owned
GOG data. Keep the SMK report in the media artifacts directory. If Python
isn't present, run `smk_probe` once per file with a timeout and check exit
status **and** stderr (see below).

```sh
LD_LIBRARY_PATH="$probe_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    python3 -B ports/portmaster/media/run_smk.py "$probe_dir/smk_probe" "$game_root"
"$probe_dir/mixer_probe" "$game_root/music/Track02.ogg" "$game_root/music/Track20.ogg"
```

The mixer probe uses the selected SDL audio driver and one playback device.
For each Ogg it requires codec identification, playback state and nonzero
signed-16-bit PCM from the mixer callback, then explicitly stops it. On a
host without an audio endpoint, `SDL_AUDIODRIVER=dummy` tests decoding only.
The probe refuses the `disk` driver to prevent game audio from being dumped.
Passing does not prove speaker output or an engine track transition.

## Pinned decoder and SMK checks

Upstream's [SourceForge project](https://sourceforge.net/projects/libsmacker/files/)
points to its [official GitHub repository](https://github.com/greg-kennedy/libsmacker).
The recipe pins Git commit `76094fb9c8e98bd5fac982c504e8d9aeff3ece01`
(1.2.0-era source including the upstream palette overlap fix), checks the
archive SHA-256 (`f28ec225f73bdf9804278bc23e7e27a1329042e0b40df405368cb29cce012306`)
before extraction, then applies `libsmacker-bounded-records.patch` and
checks the resulting `smacker.c` SHA-256
(`59c902282317f6e62bc76ab5fb24471c8509937584f0123fd55ecb5d991bb182`).
The patch bounds palette and audio records before advancing, including
disabled tracks; propagates decoding errors; clears stale PCM lengths; and
treats a valid DPCM `DataPresent == 0` bit as empty PCM. It does **not**
treat an invalid outer length as an empty record or skip any bytes on that
basis. The compiler uses signed plain `char` for the decoder and API
clients, as upstream uses `char` to return negative statuses. Any consumer
of this API must use the same convention.

Any future distribution of that shared library needs the upstream `COPYING`
and applicable LGPL-2.1-or-later source, patch and relinking provisions. No
third-party binary or source archive is included in this directory.

The sweep discovers loose `.smk` files case-insensitively and expects 8 in
`dark/movies` and 27 in `dark/shell`. It gives each file a separate process
with a 60-second timeout. The probe opens Smacker in disk-stream mode; matches
basic header dimensions, frame count and timing, Y-scale and audio metadata
against the decoder API; checks ordinal progression for exactly the declared
logical frames; reads all 256 RGB palette entries and all indexed pixels per
frame; and checks PCM presence and sample-frame alignment for every declared
track. It reports fingerprints, changes and counts, not decoded bytes.
The sweep also fails on decoder stderr because libsmacker's palette/audio
helpers do not always propagate failure through its frame API. This is
qualification for the supplied files, not an arbitrary-input hardening or
reference-rendering test. Ring-frame playback is not exercised.

## Decoder verification and open SEGUE failure

With Visual Studio 2022 x64 and official SDL2 2.32.10 and SDL2_mixer 2.8.2 VC
development SDKs, the two probes and shared libsmacker built. The SMK sweep
attempted all 35 supplied loose files; 34 passed, 15 with PCM. It failed on
`dark/movies/SEGUE.SMK` (320×240, 729 logical frames, DPCM track 0).
The patched decoder returns `SMK_ERROR` at zero-based frame 692 on both
Windows and RG353V. This is a specific refusal, not movie compatibility.

Independent container inspection (no decoder involved):

```sh
python3 -B ports/portmaster/media/inspect_smk.py "$game_root/dark/movies/SEGUE.SMK" 691 714
```

The original asset SHA-256 is
`12dfaecbc2f749532281c20af3aacf2cb76ef40975c9a5002fa6e93e3c688f37`.
The file length and declared chunk end both equal 12,411,908 bytes. The
frame table and record lengths identify video at `+1108` in frame 691 and
at `+0` in frame 714 (no audio flag); these offsets describe the container,
not usable video. Frames 692–713 all flag track 0, but
each has an invalid outer length of zero at `+0`; strict parsing cannot
establish the video start in those frames. This is not an inner
`DataPresent == 0` case or evidence for a four-byte skip. The inspector
returns failure for unresolved offsets and prints no media bytes.

Every byte from offset 12,110,616 (the start of frame 692) to EOF is zero:
301,292 bytes. The file's MD5, `b855e74e31a57626e05d554d5f00c616`, matches
the trailing recorded MD5 for `dark\movies\SEGUE.SMK` in the local
`goggame-1207658904.hashdb`. Reinstalling the same GOG build cannot restore
the absent video bits. No alternate commercial asset was used.

`ctest --test-dir "$out/aarch64" -R '^smk-audio-records$'` runs the synthetic
record tests when the CTest host can execute AArch64 binaries. Alternatively,
run `smk_audio_tests` beside `libsmacker.so.1` on a device. The nine controls
passed on Windows and RG353V, including invalid lengths with track disabled,
DPCM bitstream failures, and empty/omitted/disabled PCM replacing older data.

Windows `dummy` playback of `Track02.ogg` and `Track20.ogg` produced nonzero
PCM and halted. `Track11.ogg` was absent and failed without substitution.

## Aarch64 handheld diagnostics

Built with Zig 0.15.2 (`aarch64-linux-gnu.2.35`), using the PortMaster probe
toolchain for the SMK build (`-DMEDIA_MIXER=OFF -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON`).
For the mixer diagnostic, compiled `mixer_probe.c` against the official SDL2
2.32.10 and SDL2_mixer 2.8.2 headers and linked against copies of RG353V's
two SDL SONAMEs as link fixtures only. No SDL libraries were uploaded. `file`
and `readelf` identified all three artifacts as AArch64 ELFs. The executables
require at most `GLIBC_2.34` and `libsmacker.so.1` requires `GLIBC_2.17`.
`smk_probe` locates the adjacent `libsmacker.so.1` through `$ORIGIN`.

The private SSH runner sent just `Track02.ogg` and `Track20.ogg` to each
device and removed its diagnostic directory on return. Both tracks produced
nonzero PCM at 44.1 kHz, signed 16-bit stereo, and halted:

| Device | Linked SDL2 / mixer | SDL audio driver | Non-silent callbacks (02 / 20) |
|---|---|---|---|
| RG353V (ROCKNIX) | 2.32.10 / 2.8.0 | `pulseaudio` | 60 / 58 |
| RG353VS (AmberELEC) | 2.32.10 / 2.8.2 | `alsa` | 60 / 58 |
| RGCUBEXX (Knulli) | 2.32.8 / 2.8.1 | `alsa` | 61 / 59 |

The bare SSH probe did not work on RG353V (SSH returned no process status)
or RGCUBEXX (`Mix_OpenAudioDevice`: ALSA host is down). The successful
diagnostics reproduced only the audio-related settings observed in each
device's running frontend: `SDL_AUDIODRIVER=pulseaudio` and
`XDG_RUNTIME_DIR=/var/run/0-runtime-dir` on RG353V, and
`XDG_RUNTIME_DIR=/var/run` on RGCUBEXX. These are scoped test settings,
not launcher requirements. No frontend invocation or speaker observation
was performed.

### Stock PCM through `Mix_LoadWAV_RW`

`probe_stock_pcm.py` inventories `SOUNDS.FTG`, `soundsEx.ftg`, shell
`SOUNDS.FTG`, and loose WAVE files in the private GOG stage. It finds bounded
RIFF format and sample extents, selects one original representative per
format per source group, and transfers only those exact WAVE slices in
temporary directories. It does not convert source files or upload FTGs.
The mixer opens each sample as a bounded memory RW input and requires
nonzero PCM in the post-mix callback before stopping channel 0.

```sh
python3 -B ports/portmaster/media/probe_stock_pcm.py "$game_root" "$out/aarch64/mixer_probe" rg353vs
```

All three handhelds passed 12 representatives (512,792 bytes total per
device) from an inventory of 704 inputs. The seven input formats were
mono 8-bit at 11025, 22000, 22050, and 44100 Hz; mono 16-bit at 11025 Hz;
and stereo 8-bit at 11025 and 22050 Hz. The stock click-like
`gxclkoc0.wav` produced 1, 2, and 1 non-silent callbacks on RG353V, RG353VS,
and RGCUBEXX respectively. RG353V and RGCUBEXX used the same diagnostic-only
frontend audio wrappers as the Ogg tests. This qualifies representative
codec/mixer paths only, not every asset's entire waveform, the engine's
voice policy, or audible gameplay. Receipts: `*-pcm.log`.

### Smacker on handhelds

With the bounded decoder patch, AmberELEC's `CUBE_IN.SMK` matched the Windows
fingerprints across 40 frames and 30 PCM chunks. Knulli's `rSOUTROS.smk`
matched across 492 frames and 477 PCM chunks. A full RG353V ARM sweep attempted
all 35 loose SMKs; the 34 passing files matched Windows byte-for-byte in the
reported frame counts, palette and indexed-video fingerprints, and PCM
metadata and fingerprints. `SEGUE.SMK` returned nonzero at frame 692, and the
sweep returned 1. The old unpatched RG353V build incorrectly returned status
0 despite decoder errors; the sweep retains its stderr gate.

Receipts including `segue-frame-layout.log` and `rg353v-smk-sweep.log` are in
`artifacts/portmaster/media/*.log` and
`artifacts/portmaster/media/aarch64/elf.log`. The engine PCM voice/RIFF policy,
embedded asset discovery, and integrated movie/UI behavior are not verified.

### Production movie adapter

`MEDIA_MOVIE_BACKEND=ON` builds `darkreign_portmaster_movie` against the
same pinned shared decoder. The Linux engine also links
`darkreign_portmaster_audio` and defines `DARKREIGN_PORTMASTER_MOVIES`.
Before shell startup, bind `redsmkSetPortMasterServices` with the jailed
legacy-path opener, checked REDWIN word conversion, sole event pump and
input reset functions. The opener returns an owned seekable descriptor.
The engine must preserve the caller's checked string reference until
`redsmkInit` returns.

The decoder preflights outer records before presenting any frame, so the
known `SEGUE.SMK` failure occurs at open, with its exact frame and track.
The adapter keeps decoder objects out of legacy storage, uses an indexed
blit with pitch and clipping, and restores the shell palette on exit.
Video-only widgets keep the shell palette; looping reconstructs the
decoder state rather than letting the last frame's palette leak into the
first. Movies use bounded streamed PCM on the same SDL2_mixer device, with
no decoding, allocation or file I/O in the audio callback.

Focused controls passed for scaled/clipped blitting and the original
Windows branch syntax. On the host, the production decoder wrapper decoded
and rewound 34 stock files and refused SEGUE at frame 692. RG353VS decoded
`CUBE_IN.SMK` through the production wrapper and drained its PCM on the
game mixer backend; separate controls checked pause/resume of the original
music and queue discard. These are component results, not a qualified
Linux shell launch, visible playback, or observed skip behavior.

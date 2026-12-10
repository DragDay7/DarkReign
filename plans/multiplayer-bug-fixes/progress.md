# DarkReignRE Cross-Platform Multiplayer Bug-Fix Progress

- **Plan:** [plan.md](plan.md)
- **Authorized Agent:** `implementer` only. Update ONLY this file during execution; never edit the plan file.

## 1. Progress

**State Legend:** `not started` | `pending` | `blocked` | `ready`

| Step | State | Explanation |
|---|---|---|
| Step 1: Fix RGCUBEXX EGL Freeze, ActiveNet Lobby Join, Manual IP Timeout & LAN Port | ready | Windows Release `darkreign` and `re-net-tests` built. |
| Step 2: Enable Cross-Platform Map & Minimap Transfer on PortMaster (`src/re/net_trans.cpp`, `src/re/mm_chat.cpp`) | ready | Windows Release `darkreign` and `re-net-tests` built with portable transfer and bounded network unpack. |
| Step 3: Minimal Linux LP64 ANet Fixes (`dpcrc32`, `enumsrv2`, `uudps.c` Dual-Address) | ready | `ensure_anet()` applied the patch with `--whitespace=error`; Windows Release `darkreign-anet` built. |
| Step 4: Add Regression Tests (`tests/re_net_tests.cpp`) & Staging Rename Retry (`tools/project.py`) | ready | Windows Release targets built; focused `re-net-tests` passed with the live-server assertion. |
| Final Step: Full Verification (Windows Release + PortMaster ARM64 Zig + RGCUBEXX Cross-Host Smoke) | ready | Release builds, CTest 10/10, Python 27/27, all four ARM64 Zig targets, ELF export audit, `PASS LAN` and `PASS IP` on both peers, and scope audit passed. |

## 2. Amends

- Step 1: Initialize the host-create descriptor prefix before connection so failure diagnostics never read uninitialized address bytes.
- Step 1: Refreshed the extracted ANet cache with `ensure_anet()` after CMake's patch-marker check failed; corrected the cursor sentinel include to `mm_mouse.h` after MSVC reported C2039/C2065.
- Step 2 blocker (source inspection; validation command not run and no runtime error output): `functions.read(path="src/re/net_trans.cpp", offset=269, limit=170)` showed `NET_TRANS_unpack` using archive-provided lengths and filenames without bounds or path containment checks. `functions.grep(pattern="NET_TRANS_recv_complete|dp_USER_PLAYERDATA_PACKET_ID", path="src/re", limit=20)` identified the network call path; `NET_TRANS_recv_complete` forwards `data->data` without checking the available `data->length`. The authorized portability changes would enable this previously stubbed path on Linux without fixing its trust boundary. Resume only with plan authorization for bounded parsing and receive-directory containment while preserving the wire format.
- Step 2: The updated plan authorized the bounds and containment checks and resolved the previous blocker. The network path supplies ANet's actual length; the unchanged two-argument API remains for locally packed buffers. Archive paths are basenames, matching both host enumerators.
- Step 3: The pinned CRC sources are `demo/utils/dpcrc32.c` and `demo/utils/dpcrc32.h`, not `src/dp/dpcrc32.*`; the patch changes the files CMake actually uses. The bootstrap file owner is `get_bootstrap_list()` in this pin, so the `fclose` goes there.
- Step 3: Corrected two unified-diff context issues after the initial `git apply` check. The next `ensure_anet()` hit transient `[WinError 5]` while renaming the extracted cache; rerunning the exact step command passed without altering the cache workflow. Windows ANet still emits the pre-existing `dpio.c` C4090 warning.
- Step 4: Used the existing typed address-resolution adapter after MSVC reported C2664, and matched the stream size type after C4389. Removed a pre-existing, empty `artifacts/build/re-net-scratch` cache directory after CTest's initial scratch-existence assertion failed; reran the exact CTest command successfully.
- Final verification: Windows CTest (10/10) and Python unittest (27/27) passed. ARM64 Clang flagged the size guard's always-false comparison on LP64; replaced it with a portable unsigned overflow check. Used local packing directives and removed a stray `const` to eliminate new ANet C diagnostics without changing packing or behavior.
- Final verification: Recreated the generated ANet cache via `ensure_anet()` to verify the final nested patch with `git apply --whitespace=error`. The outer `git diff --check` interprets nested patch context prefixes as whitespace; checking the other eight tracked files separately passed. ARM64 ELF inspection confirmed all 409 ANet exports match the prior staged library and that the probe needs `libanet.so.1`. Both peers reported `PASS LAN` and `PASS IP`. Strengthened the Step 4 room-join regression to check that ANet can still use the server handle, not merely read its retained name.
- Final verification: Logged the exact ARM64 build in `artifacts/portmaster/anet-arm64-build.log`. Ninja's command audit confirmed `-Wall -Wextra -Werror` on all five modified C++ sources; none emitted warnings. Pinned ANet C sources still emit pre-existing diagnostics. Reran the full Windows suites after the final test adjustment. The scope audit found exactly the nine approved tracked files and the two existing plan-directory files; frozen tests, `syncstr.cpp`, and packaging files were untouched.

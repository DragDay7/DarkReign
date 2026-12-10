# DarkReignRE Cross-Platform Multiplayer Bug-Fix Plan (Windows x64 ↔ PortMaster ARM64)

## 1. Summary

**Authorized Agent Only:** This plan may ONLY be executed by an agent explicitly identified as `implementer`. Any other agent (including the planner or general-purpose assistants) must refuse to execute it.

- **Objective & Scope:** Fix all real multiplayer bugs within DarkReignRE (Windows x64 ↔ PortMaster ARM64 / RGCUBEXX across LAN, Direct IP, and ActiveNet lobby server `alink.iondriver.com`), with **zero** retail 32-bit `dkreign.exe` / `anet2.dll` / `dpFreeze`-`dpThaw` compatibility bloat:
  1. **RGCUBEXX freeze & connection responsiveness (`src/re/mm_mouse.cpp`, `src/re/net_session.cpp`, `src/re/net.cpp`):** Stop calling `Graph_PageUpdate()` from a background worker thread; preserve ActiveNet game-server state when joining an enumerated game room; reduce Manual IP (`topology == 4`) join timeout from 40s to 10s with failure diagnostics; use standard `WUDPLAN.DLL` port `21157` (`0x52A5`) for LAN while keeping `WINETS2.DLL` Direct IP on `4563` (`0x11D3`).
  2. **PortMaster map & minimap transfer (`src/re/net_trans.cpp`, `src/re/mm_chat.cpp`):** Replace Win32 file I/O in `net_trans.cpp` with portable `std::FILE` and remove `#ifdef DARKREIGN_PORTMASTER` / `#ifdef _WIN32` stubs from `NET_TRANS_pack`, `NET_TRANS_unpack`, `receive_minimap`, `ChatTransferClientPoll`, and `RunChatTransferClient`, pumping main-thread events/cursor during minimap receive.
  3. **Minimal Linux LP64 ANet fixes (`tools/patches/anet-0.10-win64-static.patch`, `CMakeLists.txt`, `tools/project.py`):** Fix LP64 `dp_crc32` (`unsigned long` → `uint32_t`), LP64 lobby ping / `fclose(fp)` leak in `enumsrv2.c`, and Linux `uudps.c` dual-address (`uudp_secondary`) send/receive/promote for same-LAN ActiveNet lobby traversal. Bump `ANET_PATCH_MARKER` from `host-loss v1` to `portmaster-mp v1`.
  4. **Tests & staging reliability (`tests/re_net_tests.cpp`, `tools/project.py`):** Add focused regression tests for the wait-cursor sentinel, ActiveNet game-join server preservation, `dp_crc32`, and end-to-end map transfer directory creation/unpack; add bounded `WinError 5` retry in `tools/project.py:deploy_native` so frozen staging tests do not flake.
  5. **Verification:** Windows Release direct CMake builds + full `ctest` + Python `unittest`, all 4 PortMaster ARM64 Zig targets, and cross-host Windows x64 ↔ RGCUBEXX `anet_lan_probe` LAN (`21157`) and Direct IP (`4563`) smoke checks via `ports/portmaster/run_device_probe.py rgcubexx`.
- **Out of Scope:**
  - Retail 32-bit `dkreign.exe` / `anet2.dll` compatibility, 32-bit `dpFreeze`/`dpThaw`/`servers.dat` binary serialization, `src/re/syncstr.cpp`, gameplay rules, UI layouts, frozen tests, and `ports/portmaster/package/`.
- **Test Classification:**
  - **Frozen Tests (MUST NOT modify; any failure is a hard stop):** `re-layout-tests`, `re-gl-present-tests`, `re-dynamic-viewport-tests`, `re-standalone-data-tests`, `re-instant-desktop-tests`, `re-editor-tests`, `re-editor-map-fixture`, `re-save-roundtrip-tests`, `re-save-overwrite-tests`, and all Python `tests/test_*.py` suites.
  - **Migratable Tests:** `tests/re_net_tests.cpp` (extend with new regression tests; do not weaken existing tests).
- **Recorded Decisions, Approvals & Category-Level Authority:**
  - User reverted all prior 32-bit compatibility changes and requested a clean, focused plan fixing only DarkReignRE's own cross-platform multiplayer bugs.
  - Build Windows targets directly via `tools.project.ensure_anet()` + `tools.project.cmake_path()` (`cmake --build artifacts/build --config Release --target ...`), not `tools/project.py build` (local `dkreign.exe` does not match `PACKED_SHA256`).
  - Category-level authority granted to modify `src/re/mm_mouse.cpp`, `src/re/net_session.cpp`, `src/re/net.cpp`, `src/re/net_trans.cpp`, `src/re/mm_chat.cpp`, `tools/patches/anet-0.10-win64-static.patch`, `CMakeLists.txt`, `tools/project.py`, and `tests/re_net_tests.cpp`, refresh extracted ANet via `ensure_anet()`, and run Windows + ARM64 Zig builds + `run_device_probe.py rgcubexx`.
- **Implementer Rules:** Plan file is read-only; log status and amends only in [progress.md](progress.md); self-resolve routine mechanical/build/cache issues within category-level authority (log in `Amends`); stop immediately on frozen-test regressions or out-of-plan blockers.
- **Companion File:** [progress.md](progress.md)

---

## 2. Steps

### Step 1: Fix RGCUBEXX EGL Freeze, ActiveNet Lobby Join, Manual IP Timeout & LAN Port
- **Target Files:**
  - Modify: `src/re/mm_mouse.cpp`
  - Modify: `src/re/net_session.cpp`
  - Modify: `src/re/net.cpp`
- **Preserve Untouched:** All non-cursor/non-connection menu code; `NET_SESSION_join_serverlobby` 8s timeout; `WINETS2.DLL` Direct IP port `0x11D3` (`4563`).
- **Instructions:**
  1. In `src/re/mm_mouse.cpp`:
     - Remove the background `update_cursor` thread spawn in `MenuMouseStart()` and the thread join/event wait in `MenuMouseEnd()` (calling `Graph_PageUpdate()` from a non-GL worker thread freezes EGL on RGCUBEXX).
     - Keep `worker()` (`menu_cursor_worker`) allocated as a non-null sentinel (`storage->thread = nullptr; storage->id = 0;`), `Cursor_SetCursor(0x36)` on start, and `DeleteObject(worker()); worker() = nullptr; Cursor_SetCursor(0x35);` on end so callers and wait-cursor checks still work.
  2. In `src/re/net_session.cpp`:
     - In `pump_connection_window()`: when `::dk::mm_instant::menu_cursor_worker != nullptr`, pump `Cursor_UpdateFrame(); Graph_PageUpdate();` on the main thread (throttled to ~16 ms) alongside SDL/Win32 event pumping.
     - In `NET_SESSION_connect(NET_SESSION_DESC* descriptor)`:
       - Distinguish `const bool lobby_connect = internet && descriptor == nullptr;`.
       - Only call `configure_internet_server(context)` and clear `anet::dpSetGameServerEx(context, nullptr, 0)` on failure/cancel when `lobby_connect` is true — do **NOT** reset the game server when joining an enumerated game room (`descriptor != nullptr`), which breaks ActiveNet indirect joins.
       - Define `constexpr std::uint32_t manual_ip_connect_timeout = 10000U;` and compute `const std::uint32_t open_timeout = lobby_connect ? internet_connect_timeout : (::dk::g_server_topology == 4 ? manual_ip_connect_timeout : 40000U);`.
       - On connection failure, log the topology and (when `descriptor != nullptr`) target address bytes (`descriptor->prefix + 1`) to `tactics.log`.
  3. In `src/re/net.cpp` (`NET_init`, line 261):
     - Set `parameters.portnum = (topology == 1) ? 0x52A5 : 0x11D3;` so `WUDPLAN.DLL` LAN uses standard ANet2 UDP port `21157` while `WINETS2.DLL` Direct IP stays on `4563`.
- **Validation:**
  ```powershell
  py -3 -B -c "import tools.project as p, subprocess; subprocess.run([str(p.cmake_path()), '--build', 'artifacts/build', '--config', 'Release', '--target', 'darkreign', 're-net-tests'], check=True)"
  ```

---

### Step 2: Enable Cross-Platform Map & Minimap Transfer on PortMaster (`src/re/net_trans.cpp`, `src/re/mm_chat.cpp`)
- **Target Files:**
  - Modify: `src/re/net_trans.cpp`
  - Modify: `src/re/mm_chat.cpp`
- **Preserve Untouched:** Wire archive layout (`PackHeader` 8 bytes, `PackedFile` `0x10C` bytes), zlib framing, and host transfer logic (`send_missing_minimaps`, `ChatTransferHostPoll`, `RunChatTransferHost`).
- **Instructions:**
  1. In `src/re/net_trans.cpp`:
     - Replace Win32 file I/O (`CreateFileA`, `ReadFile`, `WriteFile`, `CloseHandle`, `GetFileSize`, `SetFileAttributesA`) in `NET_TRANS_pack` and `NET_TRANS_unpack` with portable `std::FILE` (`std::fopen`, `std::fread`, `std::fwrite`, `std::fclose`) and `<filesystem>` / `<cstdio>`.
     - Remove `#ifdef DARKREIGN_PORTMASTER` stubs so `NET_TRANS_pack` and `NET_TRANS_unpack` execute identically on Windows and PortMaster Linux.
     - Normalize path separators (`'\\'` → `'/'` on `#ifndef _WIN32`) when building file paths under `directory` / `receive_directory()`.
     - **Authorized safety hardening (preserving the exact wire format):**
       - Validate archive bounds in `NET_TRANS_recv_complete` / `NET_TRANS_unpack` against the available buffer length (`data->length` when called from `NET_TRANS_recv_complete`, and `PackHeader::payload_size` + each `PackedFile` header / `compressed_size` / uncompressed `size` against remaining bytes, rejecting integer overflows or truncated streams cleanly with `0`).
       - Enforce receive-directory path containment in `NET_TRANS_unpack`: validate that each `PackedFile::filename` is NUL-terminated within `0x104` bytes, non-empty, relative (no leading `/` or `\`, no drive prefix `:`), and contains no `..` path components (single-file basename or strictly contained relative path under `receive_directory()`). Reject any invalid filename cleanly without writing outside `receive_directory()`.
  2. In `src/re/mm_chat.cpp`:
     - Add small anonymous-namespace helpers using `std::filesystem`: `normalize_path`, `ensure_directory`, `remove_file_if_exists` (clearing read-only on Windows), and `remove_empty_directory`.
     - Remove `#ifdef _WIN32` stubs from `receive_minimap(Desktop* desktop)`, `ChatTransferClientPoll(Mouse*)`, and `RunChatTransferClient()`.
     - In `receive_minimap`, pump `if (Video_HasSDLWindow()) { if (!Tactics_ProcessWinMessages()) { ::dk::g_chat_ended = 1; break; } /* throttled ~16ms Cursor_UpdateFrame + Graph_PageUpdate */ }` and `::Sleep(10);` inside the `NET_poll()` receive loop so RGCUBEXX stays responsive while receiving minimaps.
- **Validation:**
  ```powershell
  py -3 -B -c "import tools.project as p, subprocess; subprocess.run([str(p.cmake_path()), '--build', 'artifacts/build', '--config', 'Release', '--target', 'darkreign', 're-net-tests'], check=True)"
  ```

---

### Step 3: Minimal Linux LP64 ANet Fixes (`dpcrc32`, `enumsrv2`, `uudps.c` Dual-Address)
- **Target Files:**
  - Modify: `tools/patches/anet-0.10-win64-static.patch` (`h/anet.h`, `src/dp/dpcrc32.h`, `src/dp/dpcrc32.c`, `src/dp/enumsrv2.c`, `src/linux/uudp/uudps.c`)
  - Modify: `CMakeLists.txt`, `tools/project.py` (marker bump)
- **Preserve Untouched:** All existing hunks in `tools/patches/anet-0.10-win64-static.patch`. Do **NOT** touch `dpFreeze`/`dpThaw`, `dptab`, `dynatab`, `q`, `tserv`, `dpio`, or `dp2.c`.
- **Instructions:**
  1. Bump `ANET_PATCH_MARKER` from `DarkReignRE: win64 static anet2 + Linux LP64 nonblocking UDP; host-loss v1` to `DarkReignRE: win64 static anet2 + Linux LP64 nonblocking UDP; portmaster-mp v1` in `tools/patches/anet-0.10-win64-static.patch` (`h/anet.h`), `CMakeLists.txt`, and `tools/project.py`.
  2. In `tools/patches/anet-0.10-win64-static.patch`:
     - **`src/dp/dpcrc32.h` & `src/dp/dpcrc32.c`:** Replace 64-bit LP64 `unsigned long` with `uint32_t` (including `<stdint.h>` or `anet.h` fixed-width types) in `dp_crc32` and its lookup table/accumulator so Linux ARM64 and Windows x64 produce identical 32-bit CRCs.
     - **`src/dp/enumsrv2.c`:** Fix `dp_serverInfo_reserved_t` / ping wire struct fields from `long` to `int32_t`/`uint32_t` on LP64, and fix any missing `fclose(fp)` in `dp_readServerList`.
     - **`src/linux/uudp/uudps.c`:** Port dual-address (`uudp_secondary`) support mirroring Windows `wstcp.c`:
       - Define `UUDP_HDL2_NONE` (`0x01`) and `UUDP_HDL2_LIVE` (`0x02`) and packed `uudps_peer2_t { unsigned char status PACK; addr_t peer PACK; }`.
       - Add static helper `uudp_find_secondary(dcst_t secondary, const addr_t *addr)`.
       - In `commSayHi`: check `uudp_find_secondary` before adding a new handle; when `req->address2 != NULL`, store `uudps_peer2_t` in `comm->uudp_secondary` (`dcstReplaceEx` / `dcstAddEx`) with `UUDP_HDL2_LIVE` if `req->flags & comm_SAYHI_2NDLIVE`.
       - In `commTxPkt`: if `req->dest != PLAYER_BROADCAST` and secondary entry is `UUDP_HDL2_LIVE` and differs from primary, also `sendto` the secondary address (ignoring transient secondary errors if primary succeeded).
       - In `commRxPkt`: on unknown source, check `uudp_find_secondary`; if matched, promote `srcAddr` to primary (`dcstReplaceEx`), mark secondary `UUDP_HDL2_NONE`, and return the matched handle.
       - In `commPlayerInfo`: populate `resp->address2` from `uudp_secondary` when present.
  3. Refresh extracted ANet via `ensure_anet()` (verifying `git apply --whitespace=error` passes cleanly) and build `darkreign-anet`.
- **Validation:**
  ```powershell
  py -3 -B -c "import tools.project as p, subprocess; p.ensure_anet(); subprocess.run([str(p.cmake_path()), '--build', 'artifacts/build', '--config', 'Release', '--target', 'darkreign-anet'], check=True)"
  ```

---

### Step 4: Add Regression Tests (`tests/re_net_tests.cpp`) & Staging Rename Retry (`tools/project.py`)
- **Target Files:**
  - Modify: `tests/re_net_tests.cpp`
  - Modify: `tools/project.py`
- **Preserve Untouched:** All existing tests in `tests/re_net_tests.cpp`; all frozen Python tests in `tests/test_*.py`.
- **Instructions:**
  1. In `tests/re_net_tests.cpp`, add focused regression tests:
     - `menu_wait_cursor_sentinel`: verifies `MenuMouseStart()` sets `menu_cursor_worker` without spawning a background thread (`thread == nullptr`), and `MenuMouseEnd()` clears it.
     - `activnet_game_join_preserves_server`: verifies `NET_SESSION_connect(descriptor)` with a non-null descriptor does not clear the ActiveNet game server on failure.
     - `anet_crc32_32bit`: verifies `dp_crc32("123456789", 9)` returns the standard 32-bit CRC (`0xCBF43926U` or ANet's exact `dp_crc32` reference value — verify against `dpcrc32.c`).
     - `transfer_required_new_directory`: verifies `NET_TRANS_status_set_required()`, `NET_TRANS_take_required()`, `NET_TRANS_set_recv_dir`, `NET_TRANS_pack`, and `NET_TRANS_unpack` into a newly created directory.
  2. In `tools/project.py` (`deploy_native`), add a small bounded retry helper `rename_native_stage` for transient Windows `PermissionError` (`WinError 5`) during staging directory rename so `tests/test_native_staging.py` passes reliably unchanged.
- **Validation:**
  ```powershell
  py -3 -B -c "import tools.project as p, subprocess; subprocess.run([str(p.cmake_path()), '--build', 'artifacts/build', '--config', 'Release', '--target', 'darkreign', 're-net-tests', 'anet_lan_probe'], check=True)"
  ctest --test-dir artifacts/build -C Release -R re-net-tests --output-on-failure
  ```

---

### Final Step: Full Verification (Windows Release + PortMaster ARM64 Zig + RGCUBEXX Cross-Host Smoke)
- **Target Files:** None (verification only).
- **Instructions:**
  1. **Windows Full Suites:**
     ```powershell
     ctest --test-dir artifacts/build -C Release --output-on-failure
     py -3 -B -m unittest discover -s tests
     ```
  2. **PortMaster ARM64 Zig Build:**
     Rebuild `darkreign-portmaster`, `darkreign-libsmacker`, `darkreign-anet`, and `anet_lan_probe` in `artifacts/portmaster/build-zig` (verifying zero `-Wall -Wextra -Werror` warnings on our C++ targets `mm_mouse.cpp`, `net_session.cpp`, `net.cpp`, `net_trans.cpp`, `mm_chat.cpp` under CMake, clean `darkreign-anet` build, and clean `libanet.so.1` ELF exports).
  3. **Cross-Host Windows x64 ↔ RGCUBEXX ARM64 Smoke Test:**
     Run `anet_lan_probe` via `ports/portmaster/run_device_probe.py rgcubexx artifacts/portmaster/build-zig/anet_lan_probe --attach artifacts/portmaster/build-zig/libanet.so.1 --timeout 45` for both LAN (`21157` → `PASS LAN`) and Direct IP (`4563` → `PASS IP`).
  4. **Scope Audit:** Run `git status` and confirm only the 9 approved files (`CMakeLists.txt`, `src/re/mm_mouse.cpp`, `src/re/net_session.cpp`, `src/re/net.cpp`, `src/re/net_trans.cpp`, `src/re/mm_chat.cpp`, `tests/re_net_tests.cpp`, `tools/patches/anet-0.10-win64-static.patch`, `tools/project.py`) plus `plans/**` are modified, with `src/re/syncstr.cpp`, frozen tests, and `ports/portmaster/package/` untouched.
  5. Mark all steps `ready` in [progress.md](progress.md) and report the final summary to the user.

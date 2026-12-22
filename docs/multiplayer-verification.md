# Multiplayer verification

Use builds from the same multiplayer compatibility revision with matching, privately staged copies of the game data. Interoperability with the original executables or with earlier DarkReignRE revisions is not supported. The PC and handheld builds can differ in executable format, compiler, and decoded-data source; they must agree on the decoded gameplay tables and on the data that the game actually uses.

## What was qualified

- **Replay:** Windows x64, Debian WSL2 x64, RG353V ARM64, and RG CubeXX ARM64 matched Windows on all 108 stock multiplayer maps (105 base, 3 expansion, no map exclusions) and on both 100,000-act `4alien` endurance fixtures.
- **Live:** Windows, RG353V, and RG CubeXX passed the private LAN and Manual IP campaign below. Debian WSL2 x86_64 also passed a separate live Manual IP pairing with the ARM64 RG353V, with no Windows game in the session. Simultaneous Windows and WSL2 peers behind the same Windows NAT remain unqualified; the tested WSL2 topology is the separate pair. RG353VS was unavailable due to hardware power failure and was not tested in this phase.
- **Not covered:** Public Internet services, original executable interop, and physical display/input checks not independently observed.

LAN and Manual IP use different ANet transports to find and join a game, then use the same reliable round path as the Internet mode. Internet mode additionally depends on server discovery and availability, NAT behavior, and score reporting. Private LAN and Manual IP results do not qualify those Internet-only paths.

The ANet patch keeps primary-address matching first. A host record that matches the client's secondary address identifies the local client only when its join karma also matches the client's nonzero current join karma. This fixes the isolated NAT join where the server echoes the private address and the client has already learned a different mapped address.

## Checksums and evidence

The lobby exchanges the usual content checksums plus the decoded-table fingerprint, which includes the compatibility revision. `NET_CRC_diff_default` distinguishes differences in shared game data or compatibility from differences confined to transferable scenario files. Only a scenario-only mismatch may enter the normal scenario transfer path; changing a base or expansion damage table is not a scenario transfer. Bump the compatibility revision when changing simulation math, decoded-table serialization, order semantics, or the wire format.

With compatibility revision `2`, production builds take one initial hash at cycle 0 (`Stage::initial`) and then hash once per network round after interpreting orders (`Stage::dispatch`). At the qualification cadence of four acts per round, this cuts world captures from five per round to one, an expected ~5× reduction in multiplayer observer hashing overhead, not a measured frame-time speedup. The live observer compares sealed round windows, not the current state when a packet happens to arrive. A warning identifies the divergent exchange; compare the captures to locate the first divergent sampled round, cycle, and state domain. The supplemental fingerprint covers selected authoritative clock, teams, units, buildings, projectiles, AI and effects state, plus a separate digest of interpreted commands. It is not a complete memory comparison. Replay metadata includes SHA-256 identities for the staged gameplay inputs and recorded commands. The private stage additionally verifies executable, library and asset hashes.

In the per-act qualification sweep, the live negative control changed only the sampled AI account state at act 37. The first different exchange was round 9, sealed at act 42; the two captures localized the first difference to the AI domain at act 37, with matching legacy CRC. Revision `2` can identify a difference present at the round boundary, but cannot pinpoint the exact act or detect a transient state difference that resolves before dispatch.

## Offline regression verification

Run the multiplayer regression suites after building:

```powershell
ctest --test-dir artifacts/build -C Release -R 're-mp-|re-net-tests' --output-on-failure
py -3 -B -m unittest discover -s tests -p test_mp_tables.py
py -3 -B tools/check_mp_flags.py
```

These cover canonical world-state encoding, IEEE-754 floating-point and AI arithmetic normalization, pinned deterministic `openlibm` binary64 kernels, decoded-table fingerprinting, lobby compatibility classification, round wire validation, sync mismatch reporting, departure recovery, AI takeover queue isolation, and the cross-platform loading worker.

## Endurance hashing cost (measured during qualification)

These are historical observer measurements from the per-act qualification sweep, not revision `2` measurements or whole-frame or network timings. Each edition had 125,001 hash samples, 908 peak actors, and about 34.6 MB of trace. No hash sample exceeded the 50 ms budget. Values are ranges across the two editions.

| Target and compiler | Median (ms) | p95 (ms) | Max (ms) | Total (s) |
|---|---:|---:|---:|---:|
| Windows i7-12700KF, MSVC 19.44 | 0.120–0.144 | 0.458–0.468 | 5.04–5.50 | 20.83–21.77 |
| Debian WSL2 on the same host, GCC 14.2 | 0.118–0.118 | 0.236–0.241 | 3.94–4.63 | 15.65–15.99 |
| RG353V, Clang 20.1 | 1.553–1.559 | 3.216–3.234 | 5.05–5.65 | 197.19–197.72 |
| RG CubeXX, Clang 20.1 | 1.109–1.144 | 3.345–3.356 | 7.37–7.51 | 176.44–178.48 |

# GOG data reader

Link `darkreign_portmaster_data` from this CMake directory. Pass
`<port>/gamedata/dkreign.exe` to `dk::portmaster::GogData::load`. Iterate
`gog_inventory()` and use the matching `GogData::bytes(index)` to copy
unrelocated ranges to native engine storage, or use `GogData::table(name)`
for a named table. String and span entries are in Windows startup order.
The caller controls which ranges are copied to its arena and applies any
engine-specific relocation only after validation. Treat embedded VAs as
32-bit values, not host pointers.

Only the pinned English executable from the player's
[GOG copy](https://www.gog.com/en/game/dark_reign_expansion) is accepted at
runtime. The reader has no executable mapping, private data cache, or
third-party crypto/runtime dependency. The normal build uses the checked-in
metadata and requires neither game installation nor Python.

The metadata contains no original game bytes. To regenerate or check it,
use the existing Windows extractor's local pinned input (a development-only
requirement, never a player requirement):

```sh
python3 ports/portmaster/data/generate_inventory.py --packed /private/pinned/dkreign.exe --check
```

Omit `--check` to regenerate. When updating the audit, rerun both the
generator check and private parity test before using new metadata.

```sh
cmake -S ports/portmaster/tests/data -B artifacts/portmaster/p01-reader -DCMAKE_BUILD_TYPE=Release
cmake --build artifacts/portmaster/p01-reader
ctest --test-dir artifacts/portmaster/p01-reader --output-on-failure
```

To also run private parity, configure with
`-DDARKREIGN_TEST_GOG_EXE=/private/gog/dkreign.exe` and
`-DDARKREIGN_TEST_PACKED_EXE=/private/pinned/dkreign.exe`. This compares
reader metadata and SHA-256 digests for every range against the existing
extractor before relocation; it does not persist the game bytes.

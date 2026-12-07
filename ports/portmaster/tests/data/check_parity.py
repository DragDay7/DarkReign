#!/usr/bin/env python3
"""Compare per-range reader digests against the audited packed input in memory."""

import hashlib
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "data"))
from generate_inventory import audit, inventory


def verify_parity(lines, packed_exe):
    image = audit.PinnedPeImage(packed_exe)
    expected = list(inventory(image))
    if len(lines) != len(expected):
        raise ValueError(f"Reader returned {len(lines)} ranges; expected {len(expected)}")
    for received, (kind, va, size, name) in zip(lines, expected, strict=True):
        digest = hashlib.sha256(audit.pinned_bytes(image, va, size)).hexdigest()
        if received != f"{kind} {va:X} {size} {name or '-'} {digest}":
            raise ValueError(f"GOG and pinned audit differ for {kind} {va:#010x} ({size} bytes)")
    print(f"Verified all {len(expected)} metadata entries and range SHA-256 digests.")


def main():
    reader, gog_exe, packed_exe = sys.argv[1:]
    result = subprocess.run([reader, gog_exe], check=True, stdout=subprocess.PIPE, text=True)
    verify_parity(result.stdout.splitlines(), packed_exe)


if __name__ == "__main__":
    main()

"""Stage private stock terrain palettes and generated FTG/error cases for the Palstuff probe."""

import argparse
from pathlib import Path
import shutil
import struct


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gamedata", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source = args.gamedata.resolve()
    output = args.output.resolve()
    if output == source or source in output.parents:
        parser.error("stage output must be outside the private input tree")

    assets = (
        "dkreign.exe",
        "dark/PACKMAN.CFG",
        "dark/PackmnEx.cfg",
        "dark/graphics/SNOW/SNOW.PAL",
        "dark/graphics/alien/ALIEN.PAL",
    )
    for name in assets:
        destination = output / name
        destination.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(source / name, destination)

    dark = output / "dark"
    snow = (dark / "graphics/SNOW/SNOW.PAL").read_bytes()
    ftg_header = struct.pack("<4sII", b"BOTG", 12 + len(snow), 1)
    ftg_entry = struct.pack("<28sII", b"PackedSnow.pal", 12, len(snow))
    (dark / "palette-probe.ftg").write_bytes(ftg_header + snow + ftg_entry)
    (dark / "bad-signature.pal").write_bytes(b"NOP!" + snow[4:8])
    (dark / "bad-version.pal").write_bytes(b"PALS\x03\x01\x00\x00")
    (dark / "truncated.pal").write_bytes(snow[:123])
    (dark / "bad-rgb.pal").write_bytes(snow[:8] + b"\xff" + snow[9:])


if __name__ == "__main__":
    main()

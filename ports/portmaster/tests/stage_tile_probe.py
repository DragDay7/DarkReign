"""Stage stock Snow and Alien terrain assets plus two invalid TILE cases."""

import argparse
import shutil
from pathlib import Path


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
        "dkreign.exe", "dark/PACKMAN.CFG", "dark/PackmnEx.cfg",
        "dark/graphics/SNOW/SNOW.PAL", "dark/graphics/SNOW/SNOW.TIL",
        "dark/graphics/alien/ALIEN.PAL", "dark/graphics/alien/ALIEN.TIL",
    )
    for name in assets:
        destination = output / name
        destination.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(source / name, destination)
    dark = output / "dark"
    snow = bytearray((dark / "graphics/SNOW/SNOW.TIL").read_bytes())
    (dark / "truncated.til").write_bytes(snow[:-1])
    first_weight = 8 + 128 * 577 + 64 * 576 + 64 * 577
    snow[first_weight] = 255
    (dark / "bad-weights.til").write_bytes(snow)


if __name__ == "__main__":
    main()

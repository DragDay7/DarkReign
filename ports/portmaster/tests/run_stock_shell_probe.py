"""Run the non-gameplay stock shell smoke against private staged GOG inputs."""

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from hashlib import file_digest
from pathlib import Path
from struct import pack_into, unpack_from
from shutil import copyfile
from subprocess import run
from sys import executable
from tempfile import TemporaryDirectory


ART = Path("artifacts/portmaster")
DEVICES = {"rg353v": "ROCKNIX", "rg353vs": "default", "rgcubexx": "knulli"}
FIXED = (
    "dkreign.exe", "TACTICS.CFG", "dark/PACKMAN.CFG", "dark/PackmnEx.cfg",
    "dark/graphics/INTFACE/MOUSE.CRS", "dark/graphics/spriteEx.ftg", "dark/sndfx/soundsEx.ftg",
    "dark/graphics/SPRITES.FTG", "dark/sndfx/SOUNDS.FTG",
    "dark/movies/HELLO.SMK", "dark/movies/rshello.smk", "dark/scenario/MULTI/2bah/tactics.mm",
    "dark/scenario/MULTI/2bah/2bah.map", "dark/scenario/MULTI/2bah/2bah.scn",
    "music/Track02.ogg",
)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("shell", "media", "palette", "transition", "original", "expansion",
                                         "briefing-f", "briefing-i", "m01f-handoff", "m01f-move",
                                         "m01f-building-hud", "map", "ap", "instant"),
                        nargs="?", default="shell")
    parser.add_argument("--device", action="append", choices=DEVICES)
    parser.add_argument("--installed-data", action="store_true",
                        help="M01F only: copy and verify the same fixtures from the device's private install")
    args = parser.parse_args()
    mode = args.mode
    if args.installed_data and mode != "m01f-handoff":
        parser.error("--installed-data requires m01f-handoff")
    target = {"media": "native-shell-media", "palette": "native-shell-media", "transition": "native-shell-media",
              "map": "native-map-view", "ap": "native-ap-startup"}.get(mode, "native-stock-shell")
    launch_mode = mode if mode in ("media", "palette", "transition", "map", "ap") else "shell"
    shell_route = mode if mode in ("original", "expansion", "briefing-f", "briefing-i", "m01f-handoff",
                                   "m01f-move", "m01f-building-hud", "instant") else "menu"
    receipt = f"{target}-{mode}" if shell_route != "menu" or mode in ("palette", "transition") else target
    stock = ART / "private/gamedata"
    build = ART / "build-zig"
    pair = ART / "graphics/gl4es-egl-config-pair/gl4es.aarch64"
    with TemporaryDirectory(dir=ART) as scratch:
        root = Path(scratch) / "gamedata"
        if mode in ("map", "ap"):
            paths = ("dkreign.exe", "TACTICS.CFG", "dark/PACKMAN.CFG", "dark/PackmnEx.cfg",
                     "dark/graphics/INTFACE/MOUSE.CRS", "dark/graphics/FOGTILE.FOG",
                     "dark/graphics/SNOW/SNOW.PAL", "dark/graphics/SNOW/SNOW.TIL",
                     "dark/graphics/SNOW/PACKMAN.CFG", "dark/graphics/SNOW/PackmnEx.CFG",
                     "dark/graphics/SNOW/SPRITES.FTG", "dark/graphics/SNOW/spriteEx.ftg",
                     "dark/graphics/alien/ALIEN.PAL", "dark/graphics/alien/ALIEN.TIL",
                     "dark/graphics/alien/PACKMAN.CFG", "dark/graphics/alien/PackmnEx.cfg",
                     "dark/graphics/alien/SPRITEEX.FTG",
                     "dark/graphics/SPRITES.FTG", "dark/graphics/spriteEx.ftg",
                     "dark/sndfx/SOUNDS.FTG", "dark/sndfx/soundsEx.ftg",
                     "dark/scenario/FIXED/M01F/M01F.map", "dark/scenario/FIXED/FGX1/FGX1.map",
                     "dark/scenario/FIXED/M01F/M01F.SCN", "dark/scenario/FIXED/FGX1/FGX1.scn",
                     "dark/scenario/FIXED/M01F/M01FP.END", "dark/scenario/FIXED/FGX1/fgx1p.end",
                     "dark/scenario/FIXED/FGX1/fgx1sh.end", "dark/scenario/FIXED/M01F/M01F.FSM",
                     "dark/scenario/FIXED/FGX1/fgx1sh.fsm", "dark/scenario/FIXED/FGX1/gbehave.fsm",
                     *(f"dark/aip/DEF_{side:02d}_{variation}.FSM" for side in range(6) for variation in range(3)),
                     "dark/scenario/MULTI/2bah/2bah.map", "dark/scenario/MULTI/2bah/2bah.scn",
                     "dark/deftxt/GENERAL.TXT", "dark/deftxtex/GENERAL.TXT",
                     "dark/deftxt/TRNEFF.TXT", "dark/deftxtex/TRNEFF.TXT",
                     "dark/deftxt/OVLEFF.TXT", "dark/deftxtex/OVLEFF.TXT",
                     "dark/deftxt/DAMAGE.TXT", "dark/deftxtex/DAMAGE.TXT",
                     "dark/deftxt/ANIMATE.TXT", "dark/deftxtex/ANIMATE.TXT",
                     "dark/deftxt/WEAPON.TXT", "dark/deftxtex/WEAPON.TXT",
                     "dark/deftxt/UNITS.TXT", "dark/deftxtex/UNITS.TXT",
                     "dark/deftxt/OVERLAY.TXT", "dark/deftxtex/OVERLAY.TXT",
                     "dark/deftxt/BUILD.TXT", "dark/deftxtex/BUILD.TXT",
                     "dark/scenario/FIXED/FGX1/Build.txt",
                     "dark/scenario/FIXED/FGX1/ovleff.txt", "dark/scenario/FIXED/FGX1/GAMEMSG.TXT",
                     "music/Track02.ogg")
            groups = (("dark/local", {".cfg", ".txt"}), ("dark/aip", {".aip", ".h"}),
                      ("dark/graphics/INTFACE/IGI", {".bmp", ".pcx"}),
                      ("dark/scenario/FIXED/M01F", {".aip", ".h"}),
                      ("dark/scenario/FIXED/FGX1", {".aip", ".h"}),
                      ("dark/scenario/MULTI/2bah", {".aip", ".h"}))
        else:
            paths = FIXED
            groups = (
                ("dark/scenario/fixed", {".map", ".scn"}),
                ("dark/local", {".cfg", ".txt"}),
                ("dark/deftxt", {".txt"}),
                ("dark/deftxtex", {".txt"}),
                ("dark/shell", {".rli", ".rld", ".cfg", ".h", ".txt", ".ftg", ".pcx"}),
            )
        inputs = [stock / path for path in paths]
        if mode == "transition":
            inputs.append(stock / "dark/shell/CUBE02.SMK")
        if shell_route != "menu" and mode != "instant":
            intro = "rsintro.smk" if shell_route == "expansion" else "INTRO.SMK"
            inputs.append(stock / "dark/movies" / intro)
            inputs.extend(path for path in (stock / "dark/shell").iterdir() if path.suffix.lower() == ".smk")
        if mode in ("briefing-f", "briefing-i"):
            mission = "M01F" if mode == "briefing-f" else "M01I"
            inputs.extend(path for path in (stock / "dark/scenario/FIXED" / mission).iterdir() if path.is_file())
        if mode in ("m01f-handoff", "m01f-move", "m01f-building-hud"):
            inputs.extend(path for path in (stock / "dark/scenario/FIXED/M01F").iterdir() if path.is_file())
            inputs.extend(path for path in (stock / "dark/aip").iterdir() if path.is_file())
            inputs.extend(path for path in (stock / "dark/graphics/SNOW").iterdir() if path.is_file())
            inputs.extend(path for path in (stock / "dark/graphics/INTFACE/IGI").rglob("*") if path.is_file())
            inputs.extend(stock / f"dark/graphics/SLENSE2{letter}.PCX" for letter in "ABCDEFGHIJKLMNOP")
            inputs.extend(stock / "dark/graphics" / name for name in ("SPHASES.PCX", "SPHASEB.PCX", "VORTEX.PCX"))
            inputs.append(stock / "dark/graphics/FOGTILE.FOG")
            inputs.extend((stock / "dark/graphics/LOADBAR.BMP", stock / "dark/graphics/INTFACE/LOADBAR.BMP"))
        for folder, extensions in groups:
            inputs.extend(
                file for file in (stock / folder).rglob("*")
                if file.is_file() and file.suffix.lower() in extensions
            )
        installed_data = args.installed_data or mode in ("instant", "m01f-building-hud")
        if mode == "instant":
            inputs = [path for path in inputs if path.parent.name.lower() != "movies"]
            inputs.extend(path for path in (stock / "dark/scenario/MULTI").rglob("*")
                          if path.is_file() and path.suffix.lower() in (".map", ".scn", ".mm"))
            for folder in ("dark/aip", "dark/graphics/INTFACE", "dark/graphics/SNOW",
                           "dark/scenario/MULTI/2bah", "dark/scenario/MULTI/default"):
                inputs.extend(path for path in (stock / folder).rglob("*") if path.is_file())
            inputs.extend(path for path in (stock / "dark/graphics").iterdir()
                          if path.is_file() and path.suffix.lower() not in (".ftg",))
            inputs.extend(path for path in (stock / "dark/shell").iterdir()
                          if path.is_file() and path.suffix.lower() != ".smk")
        for source in inputs:
            destination = root / source.relative_to(stock)
            destination.parent.mkdir(exist_ok=True, parents=True)
            if installed_data:
                destination.touch()
            else:
                copyfile(source, destination)
        launcher = "ports/portmaster/tests/shell_media_device_probe.sh"
        fixture_args = ["--attach", str(root)]
        if installed_data:
            manifest = Path(scratch) / "stock-inputs.tsv"
            base = stock.resolve(strict=True)
            with manifest.open("w", encoding="utf-8", newline="\n") as output:
                for destination in sorted(path for path in root.rglob("*") if path.is_file()):
                    relative = destination.relative_to(root)
                    source = (base / relative).resolve(strict=True)
                    names = (source.relative_to(base).as_posix(), relative.as_posix())
                    if any(c in name for name in names for c in "\t\r\n\\"):
                        raise ValueError(f"Unsupported fixture path: {relative}")
                    with source.open("rb") as stream:
                        digest = file_digest(stream, "sha256").hexdigest()
                    print(digest, *names, sep="\t", file=output)
            fixture_args = ["--attach", str(manifest), "--attach", launcher]
            launcher = "ports/portmaster/tests/probe_from_installed_data.sh"
        if mode == "map":
            fsm = (stock / "dark/scenario/FIXED/FGX1/gbehave.fsm").read_bytes()
            after_criterion = fsm.index(b"CritTeamInRegion( 1493 0 )") + len(b"CritTeamInRegion( 1493 0 )")
            (root / "dark/scenario/FIXED/FGX1/probe-truncated.fsm").write_bytes(fsm[:after_criterion])
            malformed = root / "dark/scenario/FIXED/BADOVL/OVLEFF.ADD"
            malformed.parent.mkdir()
            overlay = (stock / "dark/deftxt/OVLEFF.TXT").read_bytes()
            malformed.write_bytes(overlay[:overlay.rindex(b"}")])
            empty = root / "dark/scenario/FIXED/EMPTYOVL/OVLEFF.TXT"
            empty.parent.mkdir()
            empty.write_bytes(b"; comment-only required definition\n")
            no_types = root / "dark/scenario/FIXED/NOTYPES/TRNEFF.TXT"
            no_types.parent.mkdir()
            no_types.write_bytes(b"SetTerrainOffense(0 -1 Z0 10)\n")
            bad_map = root / "dark/scenario/FIXED/BADMAP"
            bad_map.mkdir()
            copyfile(stock / "dark/scenario/FIXED/M01F/M01F.SCN", bad_map / "BADMAP.SCN")
            (bad_map / "BADMAP.MAP").write_bytes((stock / "dark/scenario/FIXED/M01F/M01F.map").read_bytes()[:64])
            original_map = (stock / "dark/scenario/FIXED/M01F/M01F.map").read_bytes()
            (bad_map / "BADCRE.MAP").write_bytes(original_map[:-1])
            _, _, width, height = unpack_from("<4I", original_map)
            block = 20 + width * height * 6
            bank = block + 16
            end = bank + 8
            for _ in range(height):
                words, = unpack_from("<I", original_map, end)
                end += 4 + words * 2
            missing_bank = bytearray(original_map[:bank] + bytes(4) + original_map[end:])
            pack_into("<I", missing_bank, block + 8, len(missing_bank) - block - 12)
            (bad_map / "NOBANK.MAP").write_bytes(missing_bank)
            (bad_map / "WATCH.END").write_bytes(
                b'DefineEndCondTree(0) { DefineCondState() { DefineCondition(0 0 0 0 "Watch") '
                b'{ CritTeamDestroyBuilding(1) { 152 } } } }\n'
            )
            (bad_map / "MESSAGE.END").write_bytes(
                b'DefineEndCondTree(0) { DefineCondState() { SetFlag(9 true) '
                b'TriggerMessage(PROBE_HUD_REFUSAL) DefineCondition(0 0 0 0 "Wait") { CritTimer(10) } } }\n'
            )

        def probe(device):
            process = run(
                [executable, "-B", "ports/portmaster/run_device_probe.py", device,
                 launcher, *fixture_args, "--attach", str(pair),
                 "--attach", str(build / f"{target}-probe"),
                 "--attach", str(build / "media/libsmacker.so.1"),
                 "--selector", DEVICES[device], "--arg", device, "--arg", launch_mode,
                 "--arg", shell_route, "--timeout", "115"],
                capture_output=True, text=True, timeout=170, check=False,
            )
            (ART / f"{device}-{receipt}.log").write_text(
                f"{process.returncode}\n{process.stdout}\n{process.stderr}", encoding="utf-8",
            )
            details = process.stderr[-1500:] if process.returncode else ""
            print(device, process.returncode, process.stdout[-800:], details)
            return process.returncode

        with ThreadPoolExecutor() as threads:
            return int(any(list(threads.map(probe, dict.fromkeys(args.device or DEVICES)))))


if __name__ == "__main__":
    raise SystemExit(main())

"""Run the bounded ARM definition fixtures against only their private stock inputs."""

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from shutil import copyfile, copytree
from subprocess import run
import sys
from tempfile import TemporaryDirectory


ART = Path("artifacts/portmaster")
DEVICES = ("rg353v", "rg353vs", "rgcubexx")
SPRITES = ("dark/PACKMAN.CFG", "dark/PackmnEx.cfg",
           "dark/graphics/SPRITES.FTG", "dark/graphics/spriteEx.ftg")
ANIMATIONS = (*SPRITES, "dark/deftxt/ANIMATE.TXT", "dark/deftxtex/ANIMATE.TXT")
CAMPAIGN_MAPS = ("dark/scenario/FIXED/M01F/M01F.map", "dark/scenario/FIXED/FGX1/FGX1.map")
FOG = (*CAMPAIGN_MAPS, "dark/graphics/FOGTILE.FOG")
BUILDING_TERRAIN = (CAMPAIGN_MAPS[0], "dark/graphics/FOGTILE.FOG", "dark/deftxt/OVLEFF.TXT")
BUILDING_ART = (*BUILDING_TERRAIN, "dark/graphics/SPRITES.FTG", "dark/graphics/BARREN/SPRITES.FTG")
CAMPAIGN_SCNS = ("dark/scenario/FIXED/M01F/M01F.scn", "dark/scenario/FIXED/FGX1/FGX1.scn")
AIP_INPUTS = ("dark/aip/AIPDEF.H", "dark/scenario/FIXED/M01F/M01F.AIP",
              "dark/scenario/FIXED/FGX1/fgx1shfu.aip", "dark/scenario/FIXED/FGX1/gbehave.aip")
PREREQ_INPUTS = tuple(f"dark/{edition}/{name}.TXT" for edition in ("deftxt", "deftxtex")
                      for name in ("UNITS", "BUILD"))
UNITS = (*ANIMATIONS, "dark/local/MLSTRING.CFG", "dark/local/MlstrnEx.cfg",
         "dark/sndfx/SOUNDS.FTG", "dark/sndfx/soundsEx.ftg",
         *(f"dark/{edition}/{name}.TXT" for edition in ("deftxt", "deftxtex")
           for name in ("DAMAGE", "TRNEFF", "WEAPON", "UNITS")))
INPUTS = {
    "native-sprite": SPRITES,
    "native-animation-rules": ANIMATIONS,
    "native-explosion-rules": ANIMATIONS,
    "native-overlay-rules": (*ANIMATIONS, "dark/deftxt/OVERLAY.TXT", "dark/deftxtex/OVERLAY.TXT"),
    "native-unit-rules": (*UNITS, *FOG),
    "native-unit-new-at": (*UNITS, *FOG),
    "native-unit-location": (*UNITS, *CAMPAIGN_MAPS),
    "native-unit-list": (*UNITS, *FOG),
    "native-unit-morph": SPRITES,
    "native-path-queue": (CAMPAIGN_MAPS[0],),
    "native-path-pool": (CAMPAIGN_MAPS[0],),
    "native-live-path": (CAMPAIGN_MAPS[0], "dark/deftxt/TRNEFF.TXT"),
    "native-ground-step": (*UNITS, CAMPAIGN_MAPS[0], "dark/graphics/FOGTILE.FOG"),
    "native-igi-zone": (),
    "native-igi-global": ("dark/local/MLSTRING.CFG",),
    "native-igi-event": (*UNITS, *FOG, "dark/deftxt/OVLEFF.TXT", "dark/graphics/BARREN/SPRITES.FTG"),
    "native-igi-display-startup": ("dark/PACKMAN.CFG", "dark/graphics/INTFACE/IGI", "dark/graphics/SNOW/SNOW.PAL",
                                   "dark/graphics/SNOW/SNOW.TIL", CAMPAIGN_MAPS[0]),
    "native-mp-starting-units": (*UNITS, *FOG),
    "native-transport-trail": (*UNITS, CAMPAIGN_MAPS[0], "dark/graphics/FOGTILE.FOG"),
    "native-secondary-order": (*UNITS, *FOG, "dark/deftxtex/BUILD.TXT", "dark/scenario/FIXED/FGX1/FGX1.scn",
                               "dark/scenario/FIXED/FGX6/Fgx6.map", "dark/scenario/FIXED/FGX6/Fgx6.scn"),
    "native-part-actor": UNITS,
    "native-building-type-registry": ("dark/graphics/SPRITES.FTG", "dark/graphics/barren/SPRITES.FTG",
                                      "dark/deftxt/OVLEFF.TXT", "dark/deftxt/ANIMATE.TXT"),
    "native-building-equivalence": (),
    "native-building-id": (),
    "native-building-actor-pool": (),
    "native-building-actor-init": (),
    "native-building-site": ("dark/scenario/FIXED/M01F/M01F.map", "dark/deftxt/OVLEFF.TXT",
                             "dark/graphics/SPRITES.FTG"),
    "native-building-enrollment": (*BUILDING_ART, "dark/deftxt/BUILD.TXT"),
    "native-building-completion": BUILDING_ART,
    "native-building-active-unit": (*BUILDING_ART, "dark/deftxt/BUILD.TXT"),
    "native-building-idle-animation": BUILDING_ART,
    "native-building-idle-animation-fgx1": (CAMPAIGN_MAPS[1], "dark/graphics/FOGTILE.FOG",
                                          "dark/deftxt/OVLEFF.TXT", "dark/deftxtex/OVLEFF.TXT",
                                          "dark/graphics/SPRITES.FTG", "dark/graphics/spriteEx.ftg",
                                          "dark/graphics/alien/spriteEx.ftg", "dark/scenario/FIXED/FGX1/Build.txt",
                                          "dark/scenario/FIXED/FGX1/ovleff.txt"),
    "native-building-transport-lookup": BUILDING_ART,
    "native-overlay-animation": (CAMPAIGN_MAPS[0], "dark/graphics/FOGTILE.FOG", "dark/graphics/SPRITES.FTG",
                                 "dark/graphics/BARREN/SPRITES.FTG"),
    "native-building-minimap": BUILDING_TERRAIN,
    "native-construct-queue": (),
    "native-ai-construction": ("dark/deftxt/BUILD.TXT", "dark/deftxt/UNITS.TXT"),
    "native-region": CAMPAIGN_SCNS,
    "native-endcond-ownership": (),
    "native-endcond-evaluator": (),
    "native-endcond-region-criteria": (),
    "native-endcond-victory-counts": (),
    "native-endcond-dead-items": (),
    "native-condition-parser": ("dark/scenario/FIXED/M01F/M01F.SCN", CAMPAIGN_SCNS[1],
                                "dark/scenario/FIXED/M01F/M01FP.END", "dark/scenario/FIXED/M01F/M01F.FSM",
                                "dark/scenario/FIXED/FGX1/fgx1p.end", "dark/scenario/FIXED/FGX1/fgx1sh.end",
                                "dark/scenario/FIXED/FGX1/gbehave.fsm", "dark/scenario/FIXED/FGX1/fgx1sh.fsm",
                                "dark/aip/DEF_00_0.FSM"),
    "native-condition-parser-corpus": (),
    "native-iparse-aip": AIP_INPUTS,
    "native-aip": (*AIP_INPUTS, *PREREQ_INPUTS),
    "native-aibuild-program": (*AIP_INPUTS, *PREREQ_INPUTS),
    "native-aibuild-enrollment": (),
    "native-stratmap": CAMPAIGN_MAPS,
    "native-grassfire": (*CAMPAIGN_MAPS, "dark/scenario/FIXED/M05F/M05F.map"),
    "native-ai-team-lifecycle": (),
    "native-ai-parts": (CAMPAIGN_MAPS[0], *PREREQ_INPUTS),
    "native-schedule-cleanup": (),
    "native-ai-match": (*UNITS, *AIP_INPUTS),
    "native-special-forces": (*CAMPAIGN_SCNS, "dark/scenario/FIXED/M01F/M01F.FSM",
                              "dark/scenario/FIXED/FGX1/fgx1sh.end"),
    "native-prereq": PREREQ_INPUTS,
    "native-unit-id": (),
    "native-unit-actor": CAMPAIGN_MAPS,
    "native-waypoint": ("dark/scenario/FIXED/FGX1/FGX1.scn",),
    "native-seemap": (),
    "native-fog-sweep": FOG,
    "native-fog-building": (*FOG, "dark/deftxt/OVLEFF.TXT", "dark/deftxtex/OVLEFF.TXT"),
    "native-overlay-footprint": ("dark/scenario/FIXED/M01F/M01F.map", "dark/scenario/FIXED/FGX1/FGX1.map",
                                 "dark/deftxt/OVLEFF.TXT", "dark/deftxtex/OVLEFF.TXT"),
    "native-overlay-actor": (*ANIMATIONS, "dark/deftxt/OVERLAY.TXT", "dark/deftxtex/OVERLAY.TXT",
                              "dark/scenario/FIXED/M01F/M01F.map", "dark/scenario/FIXED/FGX1/FGX1.map",
                              "dark/graphics/FOGTILE.FOG"),
    "native-sortdisp": ("dark/graphics/SPRITES.FTG",),
    "native-sound-reload": ("dark/shell/SOUNDS.FTG", "dark/sndfx/SOUNDS.FTG", "dark/sndfx/soundsEx.ftg"),
    "native-game-message": ("dark/sndfx/SOUNDS.FTG", "dark/sndfx/soundsEx.ftg",
                             "dark/scenario/FIXED/SH1/GAMEMSG.TXT", "dark/local"),
    "native-game-message-trigger": ("dark/sndfx/SOUNDS.FTG", "dark/local/GAMEMSG.TXT", "dark/local/MLSTRING.CFG"),
    "native-effect-rules": tuple(
        f"dark/{edition}/{name}.TXT"
        for edition in ("deftxt", "deftxtex") for name in ("TRNEFF", "OVLEFF")
    ),
    "native-damage-rules": ("dark/deftxt/DAMAGE.TXT", "dark/deftxtex/DAMAGE.TXT"),
}


def probe(device, target, gamedata):
    executable = {
        "native-building-idle-animation-fgx1": "native-building-idle-animation",
        "native-condition-parser-corpus": "native-condition-parser",
    }.get(target, target)
    binary = ART / f"build-zig/{executable}-probe"
    if target in ("native-sound-reload", "native-game-message-trigger"):
        mode = target.removeprefix("native-")
        launch = ["ports/portmaster/tests/shell_media_device_probe.sh", "--attach", str(binary),
                   "--arg", device, "--arg", mode, "--timeout", "60"]
    else:
        launch = [str(binary), "--arg", "gamedata"]
        if target == "native-waypoint":
            launch.extend(("--arg", "gamedata/dark/scenario/FIXED/FGX1/FGX1.scn"))
        elif target == "native-building-idle-animation-fgx1":
            launch.extend(("--arg=--fgx1",))
        elif target == "native-condition-parser-corpus":
            launch.extend(("--arg=--corpus",))
        elif target == "native-aibuild-program":
            launch.extend(("--arg", "$GAME/scenario/FIXED/M01F/overflow.aip"))
    process = run(
        [sys.executable, "-B", "ports/portmaster/run_device_probe.py", device,
         *launch, "--attach", str(gamedata)],
        capture_output=True, text=True, timeout=90, check=False,
    )
    receipt = ART / f"{device}-{target}.log"
    receipt.write_text(f"{process.returncode}\n{process.stdout}{process.stderr}", encoding="utf-8")
    details = process.stderr[-1500:] if process.returncode else ""
    print(f"{device} {target}: exit {process.returncode}\n{process.stdout}{details}", flush=True)
    return process.returncode


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("targets", nargs="*", metavar="TARGET")
    parser.add_argument("--device", action="append", choices=DEVICES)
    args = parser.parse_args()
    targets = dict.fromkeys(args.targets or (name for name in INPUTS if name != "native-condition-parser-corpus"))
    if invalid := set(targets) - INPUTS.keys():
        parser.error(f"Unknown targets: {', '.join(sorted(invalid))}")
    stock = ART / "private/gamedata"
    failures = []
    with TemporaryDirectory(dir=ART) as directory, ThreadPoolExecutor() as threads:
        for target in targets:
            gamedata = Path(directory) / target / "gamedata"
            inputs = INPUTS[target]
            if target == "native-condition-parser-corpus":
                inputs = tuple(
                    path.relative_to(stock) for folder in ("dark/aip", "dark/scenario")
                    for path in (stock / folder).rglob("*")
                    if path.is_file() and path.suffix.lower() in (".scn", ".end", ".fsm")
                )
            for name in ("dkreign.exe", *inputs):
                source = stock / name
                destination = gamedata / name
                destination.parent.mkdir(exist_ok=True, parents=True)
                if source.is_dir():
                    copytree(source, destination)
                else:
                    copyfile(source, destination)
            if target == "native-game-message":
                empty = gamedata / "dark/empty-probe-messages/GAMEMSG.TXT"
                empty.parent.mkdir()
                empty.write_bytes(b"; comment-only required definition\n")
            elif target == "native-iparse-aip":
                (gamedata / "iparse_unsupported.aip").write_bytes(b"int FixtureValue = 42;\n#if 1\n")
            elif target == "native-aip":
                copyfile("ports/portmaster/tests/fixtures/aip_profile_rows.aip", gamedata / "aip_profile_rows.aip")
                copyfile("ports/portmaster/tests/fixtures/aip_warning.aip",
                         gamedata / "dark/scenario/FIXED/M01F/aip_warning.aip")
            elif target == "native-aibuild-program":
                profile = gamedata / "dark/scenario/FIXED/M01F/M01F.AIP"
                original = profile.read_bytes()
                budget = b'"Base_building",       40,'
                if original.count(budget) != 1:
                    raise ValueError("Unexpected stock M01F base budget")
                profile.with_name("overflow.aip").write_bytes(
                    original.replace(budget, b'"Base_building",       2147483647,', 1)
                )
            jobs = [threads.submit(probe, device, target, gamedata) for device in dict.fromkeys(args.device or DEVICES)]
            failures.extend(job.result() for job in jobs)
    return int(any(failures))


if __name__ == "__main__":
    raise SystemExit(main())

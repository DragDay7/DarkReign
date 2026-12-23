#!/usr/bin/env python3
"""Copy the supported English GOG assets to a private, untracked stage."""

import argparse
from pathlib import Path
import shutil
import stat
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import project


GOG_HASH = project.PACKED_SHA256
GOG_HOTFIX_HASH = "0a4cb66129108d625a54eaba641210090dc842162816ea935ea7e37da3c50361"
ROOT_FILES = ("dkreign.exe", "TACTICS.CFG")
# Accept these only when validating an existing stage before replacing it.
LEGACY_ROOT_FILES = ("LAYOUT.CFG", "default.ldl", "language.ldl", "string.ldl", "string_e.ldl")
TOP_LEVEL_NAMES = {name.lower(): name for name in (*ROOT_FILES, "dark", "music")}
REQUIRED = (
    *ROOT_FILES, *project.NATIVE_REQUIRED_DATA, "dark/packmnex.cfg", "dark/sndfx/soundsex.ftg",
    *(f"dark/deftxtex/{name}.txt" for name in
      ("animate", "build", "damage", "general", "overlay", "ovleff", "trneff", "units", "weapon")),
    *(f"dark/scenario/fixed/{mission}/{mission}.{suffix}"
      for mission in project.STOCK_MISSIONS for suffix in ("map", "scn")),
    *(f"music/track{number:02}.ogg" for number in (*range(2, 11), *range(12, 21))),
)


def asset_index(root, *, strict, packed_exe=None, root_files=ROOT_FILES):
    project.plain_metadata(root, stat.S_ISDIR)
    paths = {}
    spellings = {}
    for source, relative in project.native_asset_files(root, root, root_files, reject_unlisted=strict):
        for path in (*relative.parents, relative):
            spelling = path.as_posix()
            other = spellings.setdefault(spelling.lower(), spelling)
            if other != spelling:
                raise RuntimeError(f"Ambiguous asset spelling: {other} and {spelling}")
        paths[relative.as_posix().lower()] = source

    if packed_exe is not None:
        project.plain_metadata(packed_exe, stat.S_ISREG)
        paths["dkreign.exe"] = packed_exe

    for name in REQUIRED:
        path = paths.get(name.lower())
        if path is None or not path.stat().st_size:
            raise RuntimeError(f"Missing or empty GOG asset: {root / name}")
    if project.sha256(paths["dkreign.exe"]) not in (GOG_HASH, GOG_HOTFIX_HASH):
        raise RuntimeError(f"Unsupported dkreign.exe: put the English GOG release in {root}")
    return paths


def rename_stage(source, destination):
    # Windows file scanners can briefly hold a private staging directory.
    for delay in (0.025, 0.075, 0.15):
        try:
            source.rename(destination)
            return
        except PermissionError as error:
            if getattr(error, "winerror", None) not in (5, 32, 33):
                raise
            time.sleep(delay)
    source.rename(destination)


def stage(source, destination, *, packed_exe=None):
    source, destination = source.absolute(), destination.absolute()
    if (source.resolve().is_relative_to(destination.resolve()) or
            destination.resolve().is_relative_to(source.resolve())):
        raise RuntimeError("Source and destination must be separate trees.")
    if packed_exe is not None and packed_exe.resolve().is_relative_to(destination.resolve()):
        raise RuntimeError("The packed executable must be outside the output tree.")
    files = asset_index(source, strict=False, packed_exe=packed_exe)
    destination.parent.mkdir(parents=True, exist_ok=True)
    previous = destination.with_name(f".{destination.name}.previous")
    if previous.exists() or previous.is_symlink():
        raise RuntimeError(f"Previous stage preserved at {previous}; inspect it before restaging.")
    if destination.exists() or destination.is_symlink():
        asset_index(destination, strict=True, root_files=(*ROOT_FILES, *LEGACY_ROOT_FILES))
    with tempfile.TemporaryDirectory(prefix=".stage-", dir=destination.parent) as temporary:
        fresh = Path(temporary) / "gamedata"
        fresh.mkdir()
        for key, path in files.items():
            if key == "dkreign.exe":
                target = fresh / key
            else:
                top, *rest = path.relative_to(source).parts
                target = fresh.joinpath(TOP_LEVEL_NAMES[top.lower()], *rest)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
        staged = asset_index(fresh, strict=True)
        if files.keys() != staged.keys() or any(
                project.sha256(path) != project.sha256(staged[name]) for name, path in files.items()):
            raise RuntimeError("The copied files do not match the private source allowlist.")
        if destination.exists():
            rename_stage(destination, previous)
        try:
            rename_stage(fresh, destination)
        except BaseException:
            if previous.exists() and not destination.exists():
                try:
                    rename_stage(previous, destination)
                except OSError as error:
                    raise RuntimeError(f"Stage update failed; previous files preserved at {previous}") from error
            raise
        if previous.exists():
            shutil.rmtree(previous)
    return len(files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gog_install", type=Path)
    parser.add_argument("private_gamedata", type=Path)
    parser.add_argument("--packed-exe", type=Path, help="Original packed GOG dkreign.exe for a private asset tree")
    args = parser.parse_args()
    try:
        count = stage(args.gog_install, args.private_gamedata, packed_exe=args.packed_exe)
    except (OSError, RuntimeError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Verified {count} privately staged files in {args.private_gamedata}")


if __name__ == "__main__":
    main()

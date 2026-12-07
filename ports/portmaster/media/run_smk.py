"""Run the bounded libsmacker decoder probe on the supplied GOG media."""

import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path, help="path to the built smk_probe executable")
    parser.add_argument("game_root", type=Path, help="user-owned GOG install or private staged root")
    args = parser.parse_args()
    if not args.probe.is_file():
        parser.error(f"no probe executable: {args.probe}")
    if not args.game_root.is_dir():
        parser.error(f"no GOG root: {args.game_root}")

    expected_locations = {"dark/movies": 8, "dark/shell": 27}
    files = sorted(
        (p for p in args.game_root.rglob("*")
         if p.suffix.lower() == ".smk" and not p.is_symlink() and p.is_file()),
        key=lambda p: p.relative_to(args.game_root).as_posix().lower(),
    )
    complete = True
    for location, expected in expected_locations.items():
        found = sum(p.parent.relative_to(args.game_root).as_posix().lower() == location for p in files)
        if found != expected:
            print(f"INVENTORY {location}: expected {expected} loose SMKs, found {found}", flush=True)
            complete = False
    passed = 0
    audio_files = 0
    for path in files:
        label = path.relative_to(args.game_root).as_posix()
        try:
            result = subprocess.run(
                [str(args.probe.resolve()), str(path)], capture_output=True,
                text=True, errors="replace", timeout=60, check=False,
            )
        except (OSError, subprocess.TimeoutExpired) as error:
            print(f"FAIL {label}: {error}", flush=True)
            continue
        # Upstream's palette/audio helpers can diagnose errors without sending
        # them up through smk_first/smk_next. Treat any stderr as a failure.
        if result.returncode != 0 or result.stderr.strip() or not result.stdout.startswith("video "):
            print(f"FAIL {label}: exit {result.returncode}\n{result.stderr.rstrip()}", flush=True)
        else:
            print(f"PASS {label}\n{result.stdout.rstrip()}", flush=True)
            passed += 1
            audio_files += any(line.startswith("track ") for line in result.stdout.splitlines())
    print(f"{passed}/{len(files)} loose SMKs passed; {audio_files} passed with PCM")
    return 0 if complete and passed == len(files) else 1


if __name__ == "__main__":
    sys.exit(main())

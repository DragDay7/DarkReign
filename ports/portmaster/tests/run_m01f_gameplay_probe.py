"""Verify live stock gameplay on RG353V using copied, hash-checked inputs."""

from hashlib import file_digest
from pathlib import Path
from subprocess import run
from sys import argv, executable
from tempfile import TemporaryDirectory


ART = Path("artifacts/portmaster")


def main():
    mode = argv[1].removeprefix("--") if argv[1:] else "gameplay"
    long_run = mode.startswith(("fgx1-", "2bah-")) or mode == "production-series"
    stock = (ART / "private/gamedata").resolve(strict=True)
    build = ART / "build-zig"
    wrapper = ART / "graphics/gl4es-egl-config-pair/gl4es.aarch64"
    with TemporaryDirectory(dir=ART) as scratch:
        manifest = Path(scratch) / "stock-inputs.tsv"
        with manifest.open("w", encoding="utf-8", newline="\n") as output:
            for path in sorted(stock.rglob("*")):
                if not path.is_file():
                    continue
                relative = path.resolve(strict=True).relative_to(stock).as_posix()
                if any(c in relative for c in "\t\r\n\\"):
                    raise ValueError(f"Unsupported fixture path: {relative}")
                with path.open("rb") as stream:
                    digest = file_digest(stream, "sha256").hexdigest()
                print(digest, relative, sep="\t", file=output)
        command = [
            executable, "-B", "ports/portmaster/run_device_probe.py", "rg353v",
            "ports/portmaster/tests/m01f_gameplay_device_probe.sh",
            "--selector", "ROCKNIX", "--timeout", "235" if long_run else "170",
        ]
        for attachment in (manifest, wrapper, build / "media/libsmacker.so.1", build / "native-m01f-gameplay-probe"):
            command.extend(("--attach", str(attachment)))
        for argument in argv[1:]:
            command.append(f"--arg={argument}")
        result = run(command, capture_output=True, timeout=285 if long_run else 220, check=False)
    receipt = ART / f"rg353v-m01f-{mode}.log"
    receipt.write_bytes(f"{result.returncode}\n".encode() + result.stdout + result.stderr)
    print(result.stdout[-1600:].decode(errors="replace"))
    print(result.stderr[-1600:].decode(errors="replace"))
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())

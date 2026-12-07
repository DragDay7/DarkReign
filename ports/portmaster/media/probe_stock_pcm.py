"""Probe exact stock WAVE slices through the installed mixer on a handheld."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile


PACKS = (
    ("base", "dark/sndfx/SOUNDS.FTG"),
    ("expansion", "dark/sndfx/soundsEx.ftg"),
    ("shell", "dark/shell/SOUNDS.FTG"),
)
PACK_ENTRY = struct.Struct("<28sII")
MAX_WAVE = 1024 * 1024


def wave_format(wave):
    if not 12 <= len(wave) <= MAX_WAVE or wave[:4] != b"RIFF" or wave[8:12] != b"WAVE":
        raise ValueError("missing bounded RIFF WAVE header")
    end = struct.unpack_from("<I", wave, 4)[0] + 8
    if end < 12 or (end != len(wave) and
                    not (end & 1 and end + 1 == len(wave) and wave[end] == 0)):
        raise ValueError("RIFF length does not match asset extent")
    pos = 12
    fmt = None
    data_bytes = None
    while pos < end:
        if end - pos < 8:
            raise ValueError("truncated RIFF chunk header")
        kind, size = struct.unpack_from("<4sI", wave, pos)
        pos += 8
        if size > end - pos:
            raise ValueError("RIFF chunk exceeds extent")
        if kind == b"fmt ":
            if fmt is not None or size < 16:
                raise ValueError("missing or duplicate PCM format")
            fmt = struct.unpack_from("<HHIIHH", wave, pos)
        elif kind == b"data":
            if fmt is None:
                raise ValueError("PCM data precedes its format")
            data_bytes = size
            # Only qualify the format and sample extent. Do not interpret
            # trailing bytes in old stock records as PCM or RIFF subchunks.
            trailing = end - pos - size
            if size & 1 and trailing:
                trailing -= 1
            break
        pos += size + (size & 1)
    if fmt is None or not data_bytes:
        raise ValueError("missing format or audio data")
    codec, channels, rate, byte_rate, stride, bits = fmt
    if (codec != 1 or channels not in (1, 2) or bits not in (8, 16)
            or not 8000 <= rate <= 48000 or stride != channels * bits // 8
            or byte_rate != rate * stride or data_bytes % stride):
        raise ValueError(f"invalid or unsupported PCM format {fmt}")
    return (codec, channels, rate, bits), trailing


def pack_waves(path):
    with path.open("rb") as stream:
        data = stream.read(32 * 1024 * 1024 + 1)
    if not 12 <= len(data) <= 32 * 1024 * 1024:
        raise ValueError(f"{path}: FTG outside probe bounds")
    magic, directory, count = struct.unpack_from("<4sII", data)
    if magic != b"BOTG" or not 12 <= directory <= len(data) or not 1 <= count <= 2048:
        raise ValueError(f"{path}: invalid FTG header")
    if count * PACK_ENTRY.size != len(data) - directory:
        raise ValueError(f"{path}: invalid FTG directory size")
    for name, offset, size in PACK_ENTRY.iter_unpack(memoryview(data)[directory:]):
        name = name.split(b"\0", maxsplit=1)[0].decode("ascii")
        if not re.fullmatch(r"[A-Za-z0-9_-]+\.wav", name, re.IGNORECASE):
            raise ValueError(f"{path}: unexpected directory entry {name!r}")
        if not 12 <= offset <= directory or not 12 <= size <= min(MAX_WAVE, directory - offset):
            raise ValueError(f"{path}:{name}: entry exceeds FTG bounds")
        yield name, data[offset:offset + size]


def loose_waves(root):
    paths = sorted(p for p in root.rglob("*")
                   if p.suffix.lower() == ".wav" and not p.is_symlink() and p.is_file())
    if len(paths) > 128:
        raise ValueError("too many loose WAVE inputs")
    for path in paths:
        if not re.fullmatch(r"[A-Za-z0-9_-]+\.wav", path.name, re.IGNORECASE):
            raise ValueError(f"{path}: unexpected loose WAVE name")
        with path.open("rb") as stream:
            yield path.name, stream.read(MAX_WAVE + 1)


def samples(label, waves):
    counts = Counter()
    selected = {}
    for name, wave in waves:
        try:
            fmt, trailing = wave_format(wave)
        except ValueError as error:
            raise ValueError(f"{label}:{name}: {error}") from error
        counts[fmt] += 1
        # Keep the stock click as the base mono/8-bit representative.
        priority = (name.lower() != "gxclkoc0.wav", bool(trailing), len(wave), name)
        if fmt not in selected or priority < selected[fmt][0]:
            selected[fmt] = (priority, name, wave)
    for fmt, (_, name, wave) in sorted(selected.items()):
        yield f"{label}-{name}", fmt, counts[fmt], wave


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_root", type=Path, help="private staged GOG data root")
    parser.add_argument("mixer_probe", type=Path, help="AArch64 mixer_probe")
    parser.add_argument("device", choices=("rg353v", "rg353vs", "rgcubexx"))
    parser.add_argument("--wrapper", type=Path,
                        help="optional diagnostic wrapper for the frontend audio environment")
    args = parser.parse_args()
    directory = Path(__file__).resolve().parent
    artifacts = directory.parents[2] / "artifacts" / "portmaster" / "media"
    mixer = args.mixer_probe.resolve(strict=True)
    binary = args.wrapper.resolve(strict=True) if args.wrapper else mixer
    runner = directory.parent / "run_device_probe.py"
    choices = []
    for label, pack in PACKS:
        choices.extend(samples(label, pack_waves(args.game_root / pack)))
    choices.extend(samples("loose", loose_waves(args.game_root)))
    if not any(name == "base-gxclkoc0.wav" for name, _, _, _ in choices):
        raise ValueError("stock click control is missing")
    if len(choices) > 32 or sum(len(wave) for _, _, _, wave in choices) > 2 * MAX_WAVE:
        raise ValueError("representative sample transfer exceeds diagnostic bounds")
    artifacts.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="pcm-", dir=artifacts) as temp:
        command = [sys.executable, "-B", str(runner), args.device, str(binary),
                   "--timeout", "30", "--arg=--wav"]
        if args.wrapper:
            command.extend(("--attach", str(mixer)))
        for name, fmt, count, wave in choices:
            path = Path(temp) / name
            path.write_bytes(wave)
            codec, channels, rate, bits = fmt
            print(f"{name}: PCM={codec} channels={channels} rate={rate} bits={bits} "
                  f"matching_inputs={count} bytes={len(wave)}", flush=True)
            command.extend(("--attach", str(path), "--arg", name))
        print(f"{len(choices)} original WAVE inputs, "
              f"{len({fmt for _, fmt, _, _ in choices})} format combinations", flush=True)
        result = subprocess.run(command, timeout=65, check=False)
    return result.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        sys.exit(str(error))

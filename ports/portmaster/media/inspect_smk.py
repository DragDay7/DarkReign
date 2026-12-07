"""Independently inspect bounded SMK container records without decoding media."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import sys


def read_exact(stream, count):
    data = stream.read(count)
    if len(data) != count:
        raise ValueError("truncated SMK")
    return data


def inspect(path, first, last):
    with path.open("rb") as stream:
        file_size = os.fstat(stream.fileno()).st_size
        if not 104 <= file_size <= 512 * 1024 * 1024:
            raise ValueError("file outside inspection size bound")
        digest = hashlib.sha256()
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(data)
        stream.seek(0)
        header = read_exact(stream, 104)
        if header[:4] not in (b"SMK2", b"SMK4"):
            raise ValueError("not an SMK2/SMK4 header")
        width, height, frames, _, flags = struct.unpack_from("<5I", header, 4)
        tree_bytes, = struct.unpack_from("<I", header, 52)
        track_formats = struct.unpack_from("<7I", header, 72)
        if not (0 <= first <= last < frames <= 20000 and last - first < 256):
            raise ValueError("frame range outside inspection bounds")
        stored = frames + (flags & 1)
        sizes = [size & ~3 for size, in struct.iter_unpack("<I", read_exact(stream, stored * 4))]
        types = read_exact(stream, stored)
        chunk_start = stream.tell() + tree_bytes
        chunk_end = chunk_start + sum(sizes)
        if chunk_end > file_size:
            raise ValueError("declared chunks exceed file")
        print(f"{path.name} sha256={digest.hexdigest()} bytes={file_size} "
              f"declared_end={chunk_end} dimensions={width}x{height} frames={frames}")
        offset = chunk_start + sum(sizes[:first])
        unresolved = 0
        for frame in range(first, last + 1):
            size = sizes[frame]
            if size > 16 * 1024 * 1024:
                raise ValueError(f"frame {frame}: exceeds inspection size bound")
            stream.seek(offset)
            chunk = read_exact(stream, size)
            kind = types[frame]
            prefix = f"frame={frame} offset={offset} size={size} flags=0x{kind:02x}"
            offset += size
            try:
                print(prefix, frame_layout(chunk, kind, track_formats))
            except ValueError as error:
                print(f"{prefix} unresolved_video_start: {error}")
                unresolved += 1
        return 1 if unresolved else 0


def frame_layout(chunk, kind, track_formats):
    pos = 0
    records = []
    if kind & 1:
        pos = 4 * chunk[0] if chunk else 0
        if not 0 < pos <= len(chunk):
            raise ValueError(f"palette length {pos}, remaining {len(chunk)}")
        records.append(f"palette_bytes={pos}")
    for track, audio_format in enumerate(track_formats):
        if not kind & (2 << track):
            continue
        remaining = len(chunk) - pos
        if remaining < 4:
            raise ValueError(f"track {track} has only {remaining} bytes for its header at +{pos}")
        size, = struct.unpack_from("<I", chunk, pos)
        if not 4 <= size <= remaining:
            raise ValueError(f"track {track} length={size} at +{pos}, remaining={remaining}")
        record = f"track{track}_bytes={size}"
        if (audio_format & 0x8C000000) == 0x80000000 and size >= 9:
            record += f" data_present={chunk[pos + 8] & 1}"
        records.append(record)
        pos += size
    records.append(f"video_start=+{pos} video_bytes={len(chunk) - pos}")
    return " ".join(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("first", type=int, help="first zero-based logical frame")
    parser.add_argument("last", type=int, help="last zero-based logical frame, inclusive")
    args = parser.parse_args()
    try:
        return inspect(args.file, args.first, args.last)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    sys.exit(main())

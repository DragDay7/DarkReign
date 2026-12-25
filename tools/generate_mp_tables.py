"""Generate the metadata-only inventory for the multiplayer table fingerprint."""

import argparse
import collections
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/research"))
import extract_dk_data as spec  # noqa: E402


SPECIAL = (
    "radar_constants", "fullscreen_blit_rects", "desktop_debug_spinner", "path_move_directions",
    "path_debug_arrows", "path_step_offsets", "path_neighbor_order", "cd_root_template", "editor_menu_button_art",
)
SCALARS = {
    "char", "int", "unsigned", "float", "double", "const char*", "RadarConstants", "LogCategory",
    "IgiBitmapRecord", "SaveType", "VideoRect", "PATH_POINT", "PathDirection",
    *(f"std::{prefix}int{bits}_t" for prefix in ("", "u") for bits in (8, 16, 32, 64)),
}
EXTENT = r"(?:[1-9]\d*|0x[0-9A-Fa-f]+)"
TABLE = re.compile(rf"extern (?:const )?(.+) ([a-zA-Z_]\w*)((?:\[{EXTENT}\])*)\s*;")
STRING = re.compile(r"extern (?:const )?char (str_[0-9A-F]{8})\[\];")


def expected_names():
    rows = (spec.TABLES, spec.READ_ONLY_VALUES, spec.MUTABLE_VALUES, spec.TEXT_TABLES,
            spec.STRING_GRIDS, spec.POINTER_TABLES)
    return [row[0] for group in rows for row in group] + list(SPECIAL)


def unique(values, what):
    duplicates = sorted(name for name, count in collections.Counter(values).items() if count != 1)
    if duplicates:
        raise ValueError(f"duplicate {what}: {', '.join(duplicates)}")


def supported(storage):
    if storage in SCALARS:
        return True
    array = re.fullmatch(rf"std::array<(.+),\s*({EXTENT})>", storage)
    return bool(array and int(array[2], 0) > 0 and supported(array[1].strip()))


def inventory(header, expected, declared):
    try:
        _, tail = header.split("namespace dk::original_data {\n", 1)
        definitions, strings = tail.split("// Named strings extracted", 1)
        strings, _ = strings.split("} // namespace dk::original_data", 1)
    except ValueError as exc:
        raise ValueError("could not locate original_data declarations") from exc

    tables = []
    for line in definitions.splitlines():
        line = line.strip()
        if not re.search(r"\bextern\b", line):
            continue
        match = TABLE.fullmatch(line)
        if not match or not supported(match[1]) or any(
                int(extent, 0) == 0 for extent in re.findall(r"\[([^\]]+)\]", match[3])):
            raise ValueError(f"unparsed or unsupported table declaration: {line}")
        tables.append(match[2])
    named = []
    for line in strings.splitlines():
        line = line.strip()
        if not re.search(r"\bextern\b", line):
            continue
        match = STRING.fullmatch(line)
        if not match:
            raise ValueError(f"unparsed or unsupported named string: {line}")
        named.append(match[1])
    unique(tables, "table declaration")
    unique(named, "named string declaration")
    unique(expected, "metadata key")
    count = len(re.findall(r"(?m)^\s*extern\b", strings))
    if len(named) != count or len(named) != len(declared) or set(named) != set(declared):
        raise ValueError("named string metadata does not match Windows declarations")
    missing, extra = set(expected) - set(tables), set(tables) - set(expected)
    if missing or extra:
        raise ValueError(f"table metadata mismatch: missing={sorted(missing)}, extra={sorted(extra)}")
    return sorted(tables), sorted(named)


def emit(tables, strings):
    out = ["// Generated multiplayer inventory; metadata only.",
           f"MP_COUNTS({len(tables)}, {len(strings)})",
           *(f"MP_TABLE({name})" for name in tables)]
    for first in range(0, len(strings), 128):
        index = first // 128
        out.append(f"MP_BEGIN_STRINGS({index})")
        out.extend(f"MP_STRING({name})" for name in strings[first:first + 128])
        out.append(f"MP_END_STRINGS({index})")
    return "\n".join(out) + "\n"


def generate(output):
    tables, strings = inventory(spec.HEADER.read_text(encoding="utf-8"), expected_names(),
                                {f"str_{va:08X}" for va in spec.declared_strings()})
    data = emit(tables, strings).encode("ascii")
    output.parent.mkdir(parents=True, exist_ok=True)
    if not output.exists() or output.read_bytes() != data:
        output.write_bytes(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    generate(parser.parse_args().output)

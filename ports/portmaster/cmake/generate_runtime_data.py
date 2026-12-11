"""Generate PortMaster declarations and PE address/layout metadata, not asset bytes."""

import argparse
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/research"))
import extract_dk_data as spec


def generate(output: Path) -> None:
    header = spec.HEADER.read_text(encoding="utf-8")
    start = header.index("#else\nextern const ") + len("#else\n")
    end = header.index("// Named strings extracted")
    declarations = header[start:end].strip()
    declarations = re.sub(r"^extern const ", "extern ", declarations, flags=re.M)
    names = re.findall(r"^extern .+? (\w+)(?:\[\d+\])*;$", declarations, re.M)
    strings = sorted(spec.declared_strings())

    layout = [
        *(f"READ({name}, 0x{va:08X});" for name, va, *_ in spec.TABLES),
        *(f"READ({name}, 0x{va:08X});" for name, va, *_ in spec.READ_ONLY_VALUES),
        *(f"READ({name}, 0x{va:08X});" for name, va, *_ in spec.MUTABLE_VALUES),
        *(f"READ({name}, 0x{va:08X});" for name, va, *_ in spec.TEXT_TABLES),
        *(f"READ_GRID({name}, 0x{va:08X}, {stride});"
          for name, va, _, stride, _ in spec.STRING_GRIDS),
        *(f"READ_POINTERS({name}, 0x{va:08X}, {value_type});"
          for name, va, _, _, value_type in spec.POINTER_TABLES),
        "READ(radar_constants, 0x005B23C0);",
        "READ(fullscreen_blit_rects, 0x005C7B90);",
        "READ_INDIRECT(desktop_debug_spinner, 0x00613000);",
        "READ(path_move_directions, 0x005C3650);",
        "READ(path_debug_arrows, 0x005C3678);",
        "READ_STEPS(path_step_offsets, 0x005C35D8);",
        "READ(path_neighbor_order, 0x005C35E0);",
        "READ(cd_root_template, 0x0060F068);",
        "READ_ART(editor_menu_button_art);",
    ]
    mapped = [line.split("(", 1)[1].split(",", 1)[0].rstrip(");") for line in layout]
    if sorted(names) != sorted(mapped):
        raise ValueError(f"Unmapped declarations or layout entries: {set(names) ^ set(mapped)}")
    files = {
        "dk_runtime_declarations.inc": declarations + "\n\n"
        + "\n".join(f"extern char str_{va:08X}[];" for va in strings),
        "dk_runtime_storage.inc": "\n".join(
            re.sub(r"^extern (.+);$", r"\1{};", line)
            for line in declarations.splitlines() if line.startswith("extern ")),
        "dk_runtime_strings.inc": "\n".join(f"STRING(str_{va:08X}, 0x{va:08X})" for va in strings),
        "dk_runtime_layout.inc": "\n".join(layout),
    }
    output.mkdir(parents=True, exist_ok=True)
    for name, text in files.items():
        path = output / name
        contents = "// Generated from dk_data.h and extract_dk_data.py (layout only).\n" + text + "\n"
        if not path.exists() or path.read_text(encoding="utf-8") != contents:
            path.write_text(contents, encoding="utf-8", newline="\n")

    generated_header = output / "core/dk_data.h"
    generated_header.parent.mkdir(exist_ok=True)
    if not generated_header.exists() or generated_header.read_text(encoding="utf-8") != header:
        generated_header.write_text(header, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    generate(parser.parse_args().output)

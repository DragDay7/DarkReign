#!/usr/bin/env python3
"""Build a PortMaster archive from an explicit, audited input tree."""

import argparse
from io import BytesIO
import json
import re
from pathlib import Path
import stat
import struct
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo
from zlib import crc32

from elftools.elf.elffile import ELFFile
from elftools.common.exceptions import ELFError


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
LAUNCHER = "Dark Reign.sh"
GAME = "darkreign.aarch64"
SMACKER = "libs.aarch64/libsmacker.so"
ANET = "libs.aarch64/libanet.so"
OMNI = "libs.aarch64/libomni_osk.so"
LICENSES = tuple(f"licenses/LICENSE-{name}.txt" for name in
                 ("DarkReign", "libsmacker", "ANet", "zlib", "OmniOSK", "DearImGui"))
PNG_FILES = ("screenshot.png", "cover.png")
DEPENDENCY_PATCHES = ("libsmacker-bounded-records.patch", "anet-0.10-win64-static.patch")
REQUIRED = {GAME, SMACKER, ANET, OMNI, PNG_FILES[0]}
EMPTY_DIRS = {"conf", "save"}
SDL = "libSDL2-2.0.so.0"
MIXER = "libSDL2_mixer-2.0.so.0"
SYSTEM = {"libc.so.6", "libm.so.6", "libstdc++.so.6", "libgcc_s.so.1", "libdl.so.2", "libpthread.so.0"}
SMACKER_SONAMES = {"libsmacker.so", "libsmacker.so.1"}
ANET_SONAMES = {"libanet.so", "libanet.so.1"}
MAX_FILE = 100_000_000


def plain(path, predicate):
    info = path.lstat()
    if (not predicate(info.st_mode) or
            getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError(f"Not a plain file or directory: {path}")
    return info


def read_file(path, limit=MAX_FILE):
    info = plain(path, stat.S_ISREG)
    if not 0 < info.st_size <= limit:
        raise ValueError(f"Empty or oversized input: {path}")
    with path.open("rb") as source:
        data = source.read(limit + 1)
    if len(data) != info.st_size:
        raise ValueError(f"Input size changed while reading: {path}")
    return data


def read_inputs(root):
    for path in (*reversed(root.parents), root):
        plain(path, stat.S_ISDIR)
    files = {}
    pending = [root]
    while pending:
        for path in pending.pop().iterdir():
            name = path.relative_to(root).as_posix()
            if name in EMPTY_DIRS:
                plain(path, stat.S_ISDIR)
                if any(path.iterdir()):
                    raise ValueError(f"Input directory must be empty: {path}")
            elif name == "libs.aarch64":
                plain(path, stat.S_ISDIR)
                pending.append(path)
            elif name in REQUIRED or name == PNG_FILES[1]:
                files[name] = read_file(path, 100_000 if name in PNG_FILES else MAX_FILE)
            else:
                raise ValueError(f"Unexpected package input: {path}")
    if missing := REQUIRED - files.keys():
        raise ValueError("Missing package inputs: " + ", ".join(sorted(missing)))
    return files


def check_linkage(name, needed, soname, smacker_soname, anet_soname):
    expected = {GAME: {SDL, MIXER, smacker_soname, anet_soname},
                SMACKER: set(), ANET: set(), OMNI: {SDL}}[name]
    if forbidden := needed - SYSTEM - expected:
        raise ValueError(f"{name}: forbidden DT_NEEDED: {', '.join(sorted(forbidden))}")
    if missing := expected - needed:
        raise ValueError(f"{name}: missing DT_NEEDED: {', '.join(sorted(missing))}")
    if name == SMACKER and soname not in SMACKER_SONAMES:
        raise ValueError(f"{name}: unexpected SONAME {soname}")
    if name == ANET and soname not in ANET_SONAMES:
        raise ValueError(f"{name}: unexpected SONAME {soname}")
    if name == OMNI and soname not in (None, "libomni_osk.so"):
        raise ValueError(f"{name}: unexpected SONAME {soname}")


def elf_info(data, name):
    elf = ELFFile(BytesIO(data))
    if (elf.elfclass != 64 or not elf.little_endian or elf["e_machine"] != "EM_AARCH64" or
            elf["e_type"] not in ({"ET_DYN", "ET_EXEC"} if name == GAME else {"ET_DYN"})):
        raise ValueError(f"{name}: expected a little-endian AArch64 ELF")
    section = elf.get_section_by_name(".dynamic")
    if section is None:
        raise ValueError(f"{name}: no dynamic tags")
    tags = list(section.iter_tags())
    if any(tag.entry.d_tag in {"DT_RPATH", "DT_RUNPATH"} for tag in tags):
        raise ValueError(f"{name}: RPATH/RUNPATH is forbidden")
    symbols = elf.get_section_by_name(".dynsym")
    if symbols is not None:
        for symbol in symbols.iter_symbols():
            if (symbol["st_shndx"] == "SHN_UNDEF" and symbol.name.startswith("gl") and
                    symbol.name[2:3].isupper()):
                raise ValueError(f"{name}: unresolved graphics import {symbol.name}")
    needed = {tag.needed for tag in tags if tag.entry.d_tag == "DT_NEEDED"}
    soname = next((tag.soname for tag in tags if tag.entry.d_tag == "DT_SONAME"), None)
    versions = elf.get_section_by_name(".gnu.version_r")
    glibc = []
    if versions is not None:
        for _, auxiliary in versions.iter_versions():
            for entry in auxiliary:
                if entry.name.startswith("GLIBC_"):
                    glibc.append(tuple(map(int, entry.name.removeprefix("GLIBC_").split("."))))
    return needed, soname, max(glibc, default=(0, 0))


def check_png(data, name):
    if len(data) > 100_000 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{name}: expected a PNG at most 100 KB")
    offset = 8
    has_pixels = False
    while offset + 12 <= len(data):
        size, kind = struct.unpack_from(">I4s", data, offset)
        start, end = offset + 8, offset + 8 + size
        if end + 4 > len(data) or crc32(data[offset + 4:end]) != struct.unpack_from(">I", data, end)[0]:
            raise ValueError(f"{name}: corrupt PNG chunk")
        if offset == 8:
            if kind != b"IHDR" or size != 13 or struct.unpack_from(">II", data, start) != (640, 480):
                raise ValueError(f"{name}: expected a 640x480 PNG")
        if kind in (b"acTL", b"fcTL", b"fdAT"):
            raise ValueError(f"{name}: expected a single frame")
        if kind == b"IDAT" and size:
            has_pixels = True
        if kind == b"IEND" and not size and end + 4 == len(data) and has_pixels:
            return
        offset = end + 4
    raise ValueError(f"{name}: incomplete PNG")


def make_package(inputs, output, layout):
    if layout not in ("testing", "pr"):
        raise ValueError(f"Unknown layout: {layout}")
    inputs = inputs.absolute()
    output = output.absolute()
    if output.resolve().is_relative_to(inputs.resolve()):
        raise ValueError("Keep the ZIP outside the input directory.")
    files = read_inputs(inputs)
    metadata = {name: read_file(HERE / f"{name}.in").replace(b"\r\n", b"\n")
                for name in ("port.json", "README.md")}
    version = re.search(rb"(?im)^project\(DarkReign[ \t]+VERSION[ \t]+([0-9]+(?:\.[0-9]+){1,3})[ \t]",
                        read_file(ROOT / "CMakeLists.txt"))
    if version is None:
        raise ValueError("Missing Dark Reign Reconstruction version in CMakeLists.txt")
    for name in metadata:
        token = b"@RECONSTRUCTION_VERSION@"
        if metadata[name].count(token) != 1:
            raise ValueError(f"{name}: missing or invalid reconstruction version template token")
        metadata[name] = metadata[name].replace(token, version[1])
    metadata["gameinfo.xml"] = read_file(HERE / "gameinfo.xml").replace(b"\r\n", b"\n")
    metadata.update({name: files.pop(name) for name in PNG_FILES if name in files})
    for name in PNG_FILES:
        if name in metadata:
            check_png(metadata[name], name)
    for name in LICENSES:
        files[name] = read_file(HERE / name)
    patches = {}
    for name in DEPENDENCY_PATCHES:
        patches[name] = read_file(ROOT / "tools/patches" / name).replace(b"\r\n", b"\n")
    patches["build-omniosk.bash"] = read_file(HERE / "build-omniosk.bash").replace(b"\r\n", b"\n")
    if layout == "testing":
        controls = re.search(rb"(?ms)^## Controls\n\n(.*?)(?=^## )", metadata["README.md"])
        thread = read_file(HERE / "testing_thread.txt").replace(b"\r\n", b"\n")
        if controls is None or thread.count(b"@CONTROLS@") != 1:
            raise ValueError("Missing or invalid testing thread controls template")
        metadata["testing_thread.txt"] = thread.replace(b"@CONTROLS@", controls[1].strip())
    info = {name: elf_info(files[name], name) for name in (SMACKER, ANET, GAME, OMNI)}
    smacker_soname = info[SMACKER][1]
    anet_soname = info[ANET][1]
    for name, (needed, soname, _) in info.items():
        check_linkage(name, needed, soname, smacker_soname, anet_soname)
    floor = max(value[2] for value in info.values())
    if not (0, 0) < floor <= (2, 35):
        raise ValueError(f"Invalid target GLIBC floor: {floor}")
    port = json.loads(metadata["port.json"])
    if port["attr"]["min_glibc"] != "@MIN_GLIBC@":
        raise ValueError("Missing minimum-glibc template token")
    port["attr"]["min_glibc"] = ".".join(map(str, floor))
    metadata["port.json"] = (json.dumps(port, indent=2) + "\n").encode()
    files[f"libs.aarch64/{smacker_soname}"] = files.pop(SMACKER)
    files[f"libs.aarch64/{anet_soname}"] = files.pop(ANET)

    launcher = read_file(HERE / LAUNCHER)
    if b"\r" in launcher:
        raise ValueError(f"{LAUNCHER}: required LF line endings")
    members = {LAUNCHER: launcher}
    members.update({f"darkreign/{name}": data for name, data in files.items()})
    prefix = "darkreign/" if layout == "testing" else ""
    members.update({prefix + name: data for name, data in metadata.items()})
    members.update({f"darkreign/{name}/": b"" for name in EMPTY_DIRS})
    members.update({f"{prefix}patches/{name}": data for name, data in patches.items()})

    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".zip", delete=False) as temporary:
        path = Path(temporary.name)
    try:
        with ZipFile(path, "w") as archive:
            for name, data in sorted(members.items()):
                member = ZipInfo(name)
                member.create_system = 3
                directory = name.endswith("/")
                executable = name in {LAUNCHER, f"darkreign/{GAME}"}
                mode = (stat.S_IFDIR | 0o755) if directory else (stat.S_IFREG | (0o755 if executable else 0o644))
                member.external_attr = (mode << 16) | (0x10 if directory else 0)
                archive.writestr(member, data, compress_type=ZIP_DEFLATED)
        path.replace(output)
    finally:
        path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--layout", choices=("testing", "pr"), required=True)
    parser.add_argument("--inputs", type=Path, required=True, help="Audited binary and image input tree")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/portmaster/darkreign.zip")
    args = parser.parse_args()
    try:
        make_package(args.inputs, args.output, args.layout)
    except (OSError, ValueError, ELFError) as error:
        parser.exit(1, f"{error}\n")
    print(args.output)


if __name__ == "__main__":
    main()

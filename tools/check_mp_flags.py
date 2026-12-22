"""Audit effective compiler commands for multiplayer simulation arithmetic."""

import json
from pathlib import Path
import re
import shlex
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
WIN = ROOT / "artifacts/build"
LINUX = ROOT / "artifacts/build-linux"
ARM = ROOT / "artifacts/portmaster/build-zig"
STRICT = {
    "ai/aibuild.cpp", "core/expressn.cpp", "core/geom.cpp", "core/sortlist.cpp",
    "io/parse_it.cpp", "render/palstuff.cpp", "render/swave.cpp", "render/vortex.cpp",
    "sim/schedule.cpp", "sim/unitact.cpp", "sim/unitmove.cpp", "sim/unitproc.cpp",
    "sim/weapon.cpp", "world/pathsrch.cpp", "world/pathsrch_astar.cpp", "world/terrain.cpp",
}
FAST = {"render/phaseeff.cpp", "render/plasma.cpp"}
FUSED = re.compile(r"\b(?:fmadd|fmsub|fnmadd|fnmsub|fmla|fmls)\b", re.I)
ARITHMETIC = {
    "sim/schedule.cpp": {"Schedule_Compute_Flow_Values"},
    "sim/weapon.cpp": {"Projectile_Update", "Weapon_TargetInRange"},
    "ai/ai_match.cpp": {"AI_Match_Get_Unit_Strength"},
    "render/vortex.cpp": {"VORTEX_UpdateDamage"},
}


def require(value, message):
    if not value:
        raise ValueError(message)


def source(path):
    normalized = str(path).lower().replace("\\", "/")
    require("/src/re/" in normalized, f"source outside engine: {path}")
    return normalized.split("/src/re/", 1)[1]


def windows():
    project = ET.parse(WIN / "darkreign-engine.vcxproj")
    files = {source(item.attrib["Include"]) for item in project.findall(".//{*}ClCompile")
             if item.attrib.get("Include", "").lower().endswith(".cpp")}
    require(files, "no C++ sources in the Visual Studio engine project")
    tlog = WIN / "darkreign-engine.dir/Release/darkreign-engine.tlog/CL.command.1.tlog"
    records = {}
    paths = []
    for line in tlog.read_text(encoding="utf-16").splitlines():
        if line.startswith("^"):
            paths = [source(path) for path in line[1:].split("|") if path.lower().endswith(".cpp")]
        elif paths:
            for path in paths:
                require(path not in records, f"duplicate evaluated MSBuild command for {path}")
                records[path] = re.findall(r'(?:[^\s"]+|"[^"]*")+', line.lower())
            paths = []
    require(records.keys() == files, f"MSBuild command inventory mismatch: {records.keys() ^ files}")
    if "third_party/openlibm/sim_math.cpp" in files:
        STRICT.add("third_party/openlibm/sim_math.cpp")
    require(STRICT | FAST <= files, f"missing C++ engine sources in MSBuild: {(STRICT | FAST) - files}")
    for path, args in records.items():
        require("/j" not in args and "-j" not in args, f"{path}: unsigned MSVC char")
        flags = [arg.removeprefix("-").removeprefix("/") for arg in args
                 if arg.startswith(("/fp:", "-fp:"))]
        expected = ["fp:strict"] if path in STRICT else ["fp:fast"] if path in FAST else []
        require(flags == expected or (not expected and flags == ["fp:precise"]),
                f"{path}: MSVC FP options {flags} do not match {expected or 'default precise'}")
    print(f"MSBuild Release: {len(files)} evaluated engine C++ commands")
    return files


def unix(build, windows_sources):
    entries = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    records = {}
    for entry in entries:
        command = entry.get("arguments") or shlex.split(entry["command"])
        if "CMakeFiles/darkreign-engine.dir/" not in entry.get("output", entry.get("command", "")).replace("\\", "/"):
            continue
        if not entry["file"].lower().endswith(".cpp"):
            continue
        name = source(entry["file"])
        require(name not in records, f"{build.name}: duplicate engine command for {name}")
        records[name] = command
    expected = windows_sources - {"core/dk_data.cpp"}
    expected |= {"core/dk_data_runtime.cpp", "core/dk_pe32_loader.cpp", "platform/dk_platform_posix.cpp"}
    if build == ARM:
        expected.add("platform/handheld_input.cpp")
    require(records.keys() == expected, f"{build.name}: engine inventory mismatch: {records.keys() ^ expected}")
    forbidden = {"-ffast-math", "-Ofast", "-funsafe-math-optimizations", "-fassociative-math",
                 "-freciprocal-math", "-fno-signed-zeros", "-ffinite-math-only", "-funsigned-char", "/J"}
    for name, args in records.items():
        conflicts = forbidden.intersection(args)
        contract = {arg for arg in args if arg.startswith("-ffp-contract=")}
        require(not conflicts and contract == {"-ffp-contract=off"} and "-fsigned-char" in args,
                f"{build.name}/{name}: invalid options (FP contraction {contract}, conflicts {conflicts})")
    print(f"{build.name}: {len(records)} evaluated engine C++ commands")


def wsl(*args, check=True):
    return subprocess.run(["wsl.exe", "-d", "Debian", "--", *args], cwd=ROOT, timeout=30,
                          capture_output=True, text=True, check=check)


def disassemble():
    find = wsl("sh", "-c", "command -v aarch64-linux-gnu-objdump || command -v llvm-objdump || "
               "command -v llvm-objdump-19 || command -v llvm-objdump-18", check=False)
    if find.returncode:
        print("ARM disassembly unavailable (no target-capable objdump in Debian WSL)")
        return
    tool = find.stdout.strip()
    for path, functions in ARITHMETIC.items():
        obj = ARM.relative_to(ROOT).as_posix() + "/CMakeFiles/darkreign-engine.dir/src/re/" + path + ".o"
        text = wsl(tool, "-d", "-C", obj).stdout
        seen = set()
        current = None
        for line in text.splitlines():
            label = re.match(r"^\s*[0-9a-f]+ <(.*)>:$", line)
            if label:
                current = next((name for name in functions if f"dk::{name}(" in label.group(1)), None)
                if current:
                    seen.add(current)
            elif current:
                require(not FUSED.search(line), f"{path}:{current}: fused arithmetic: {line.strip()}")
        require(seen == functions, f"{path}: missing disassembly for {functions - seen}")
    print(f"ARM: no fused instructions in scheduled functions ({tool})")


def gameplay_calls():
    for relative, name, calls in (
            ("core/geom.cpp", "Geom_VectorToAngle", {"Atan2": 1}),
            ("core/expressn.cpp", "native_pow", {"Pow": 1}),
            ("render/swave.cpp", "Swave_Construct", {"Atan": 1, "Sin": 2, "Cos": 2})):
        text = (ROOT / "src/re" / relative).read_text(encoding="utf-8")
        # These top-level definitions follow the repository's column-zero
        # closing-brace convention; nested scopes are indented.
        match = re.search(rf"(?ms)^\w[^\n]*\b{name}\([^\n]*\)\s*\{{(.*?)^\}}", text)
        require(match, f"missing authoritative body: {relative}:{name}")
        body = match[1]
        require(not re.search(r"\b(?:atan2?|sin|cos|pow|tan)\s*\(", body),
                f"host transcendental in {relative}:{name}")
        for kernel, count in calls.items():
            require(len(re.findall(rf"\bsim_math::{kernel}\s*\(", body)) == count,
                    f"{relative}:{name}: expected {count} calls to {kernel}")
    print("Authoritative geometry, expression and shockwave call sites use pinned kernels")


def main():
    try:
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        require(re.search(r"target_compile_options\(darkreign-engine\s+PRIVATE\s+"
                          r"\$<\$<COMPILE_LANGUAGE:CXX>:-ffp-contract=off;-fsigned-char>\)", cmake),
                "engine must own its GNU/Clang options directly")
        sources = windows()
        unix(LINUX, sources)
        unix(ARM, sources)
        disassemble()
        gameplay_calls()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"FP audit failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

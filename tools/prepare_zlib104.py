"""Prepare warning-clean build copies of the pinned zlib 1.0.4 C sources."""

import argparse
import re
from pathlib import Path


OLD_DEFINITION = re.compile(
    r"^(?P<prefix>(?:\w+[ \t*]+)+\w+)[ \t]*\("
    r"(?P<names>\w+(?:\s*,\s*\w+)*)\)[ \t]*\n"
    r"(?P<declarations>(?:(?![#{])[^;\n]+;[ \t]*(?:/\*[^\n]*?\*/)?[ \t]*\n)+)"
    r"(?P<comment>/\*(?:(?!\*/)[\s\S])*?\*/[ \t]*\n)?"
    r"(?=\{)",
    re.MULTILINE,
)

SOURCES = (
    "adler32.c", "compress.c", "deflate.c", "infblock.c", "infcodes.c",
    "inffast.c", "inflate.c", "inftrees.c", "infutil.c", "trees.c",
    "uncompr.c", "zutil.c",
)


def modernize_definition(match: re.Match[str]) -> str:
    declarations = {}
    for line in match["declarations"].splitlines():
        declaration = line.split(";", 1)[0].strip()
        for index, declarator in enumerate(declaration.split(",")):
            part = re.fullmatch(r"(.*?)(\**)[ \t]*(\w+)(\[\])?", declarator.strip())
            if not part:
                raise ValueError(f"Unrecognized parameter: {declarator}")
            qualifiers, stars, name, suffix = part.groups()
            if index == 0:
                parameter_type = qualifiers.strip()
            elif qualifiers.strip():
                raise ValueError(f"Unexpected type in parameter: {declarator}")
            if not parameter_type or name in declarations:
                raise ValueError(f"Invalid parameter: {declarator}")
            declarations[name] = f"{parameter_type} {stars}{name}{suffix or ''}"
    names = [name.strip() for name in match["names"].split(",")]
    if set(names) != declarations.keys():
        raise ValueError(f"Parameter names do not match {match['prefix']}")
    return f"{match['prefix']}({', '.join(declarations[name] for name in names)})\n{match['comment'] or ''}"


def prepare(name: str, source: str) -> str:
    if name.endswith(".c"):
        result, count = OLD_DEFINITION.subn(modernize_definition, source)
        if count == 0:
            raise ValueError(f"No old-style definitions found in {name}")
    else:
        result = source

    # Preserve the original narrowing of packed tree codes and stream counters.
    replacements = {
        "trees.c": {
            "static_dtree[n].Code = bi_reverse((unsigned)n, 5);":
                "static_dtree[n].Code = (ush)bi_reverse((unsigned)n, 5);",
            "tree[n].Code = bi_reverse(next_code[len]++, len);":
                "tree[n].Code = (ush)bi_reverse(next_code[len]++, len);",
            "s->bl_tree[curlen].Freq += count;":
                "s->bl_tree[curlen].Freq = (ush)(s->bl_tree[curlen].Freq + count);",
        },
        "deflate.c": {
            "s->prev[(str) & s->w_mask] = match_head = s->head[s->ins_h],":
                "s->prev[(str) & s->w_mask] = (Pos)(match_head = s->head[s->ins_h]),",
        },
        "infutil.h": {
            "z->total_in+=p-z->next_in;": "z->total_in+=(uLong)(p-z->next_in);",
        },
        "inflate.c": {
            "z->total_in += p - z->next_in;": "z->total_in += (uLong)(p - z->next_in);",
        },
    }
    for before, after in replacements.get(name, {}).items():
        if result.count(before) != 1:
            raise ValueError(f"Unexpected {name} input: {before}")
        result = result.replace(before, after)
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve() or args.source.resolve() in args.output.resolve().parents:
        parser.error("output must be outside the vendor directory")
    generated = {
        name: prepare(name, (args.source / name).read_text(encoding="ascii"))
        for name in (*SOURCES, "infutil.h")
    }
    args.output.mkdir(parents=True, exist_ok=True)
    for name, result in generated.items():
        (args.output / name).write_text(result, encoding="ascii", newline="\n")


if __name__ == "__main__":
    main()

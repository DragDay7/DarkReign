"""Convert the approved settings mockup to the game's embedded backdrop."""

import argparse
from pathlib import Path
import zlib


def emit_array(name, values, columns):
    rows = [
        "    " + ", ".join(f"0x{value:02x}" for value in values[start:start + columns]) + ","
        for start in range(0, len(values), columns)
    ]
    return f"constexpr std::uint8_t {name}[]{{\n" + "\n".join(rows) + "\n};\n"


def clear_label(frame, bounds):
    from PIL import Image, ImageFilter

    face = frame.crop(bounds)
    pixels = face.load()
    mask = Image.new("L", face.size)
    mask.putdata([
        255 if pixels[x, y][0] > 82 and pixels[x, y][1] > 50 else 0
        for y in range(face.height) for x in range(face.width)
    ])
    mask = mask.filter(ImageFilter.MaxFilter(3))
    ink = mask.load()
    # Keep the original finish everywhere except the glyphs and their soft
    # edges. Sample the surrounding face instead of tiling a rectangular patch.
    for y in range(face.height):
        for x in range(face.width):
            if not ink[x, y]:
                continue
            samples = []
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                px, py = x + dx, y + dy
                distance = 1
                while 0 <= px < face.width and 0 <= py < face.height:
                    if not ink[px, py]:
                        samples.append((pixels[px, py], 1 / distance))
                        break
                    px, py = px + dx, py + dy
                    distance += 1
            weight = sum(w for _, w in samples)
            frame.putpixel((bounds[0] + x, bounds[1] + y), tuple(
                round(sum(color[i] * w for color, w in samples) / weight) for i in range(3)
            ))


def generate(source):
    from PIL import Image, ImageDraw, ImageEnhance

    with Image.open(source) as image:
        original = image.convert("RGB").resize((640, 480), Image.Resampling.BOX)
    frame = original.copy()
    face = frame.getpixel((320, 350))
    draw = ImageDraw.Draw(frame)
    # Keep the actual tabs, hardware and footer. Blank all typography so
    # the runtime can draw the native shell font for every label.
    draw.rectangle((101, 140, 540, 276), fill=face)
    draw.rectangle((262, 1, 377, 19), fill=frame.getpixel((254, 5)))
    for bounds in (
        (150, 73, 220, 88), (306, 73, 351, 88), (438, 73, 504, 88),
        (110, 421, 150, 441), (290, 421, 354, 441), (488, 421, 537, 441),
    ):
        clear_label(frame, bounds)

    # Store alternate tab strips below the backdrop, sampled from the mockup's
    # existing tab faces. Keep the hardware around and between them untouched.
    strip = frame.crop((0, 66, 640, 97))
    def active_strip(left, right):
        active = strip.copy()
        for y in range(5, 25):
            inset = max(0, 8 - y)
            for x in range(123 + inset, 248 - inset):
                # Sample the inactive Display face row for row, preserving the rim.
                source_x = 406 + (x - 123) * 119 // 124
                active.putpixel((x, y), strip.getpixel((source_x, y)))
            for x in range(left + inset, right - inset):
                r, g, b = strip.getpixel((x, y))
                active.putpixel((x, y), (r // 4, g // 4, b // 4))
        return active

    # Reuse the tab's inset metal as the setting control skin. Stretch only
    # the center so the angled ends stay the same size as the surrounding UI.
    tab_face = frame.crop((398, 66, 532, 96))
    control_width, control_height, end_width = 207, 27, 13
    control = Image.new("RGB", (control_width, tab_face.height))
    control.paste(tab_face.crop((0, 0, end_width, tab_face.height)), (0, 0))
    middle = tab_face.crop((end_width, 0, tab_face.width - end_width, tab_face.height))
    control.paste(middle.resize((control_width - 2 * end_width, tab_face.height), Image.Resampling.BOX),
                  (end_width, 0))
    control.paste(tab_face.crop((tab_face.width - end_width, 0, tab_face.width, tab_face.height)),
                  (control_width - end_width, 0))
    control = ImageEnhance.Brightness(control.resize((control_width, control_height), Image.Resampling.BOX)).enhance(0.82)

    # Match the main menu's cooler header metal, copper rails and warmer
    # footer in unlit palette space. Blend the grade between materials
    # without changing the mockup's pixels' positions or silhouette.
    header = (0.58, 0.65, 0.66)
    rails = (0.59, 0.61, 0.54)
    footer = (0.63, 0.62, 0.51)
    base = (0.76, 0.65, 0.78)

    def blend(a, b, weight):
        weight = min(1, max(0, weight))
        return tuple(lo + (hi - lo) * weight for lo, hi in zip(a, b))

    def grade(image, gains_at_row):
        result = Image.new("RGB", image.size)
        for y in range(image.height):
            gains = gains_at_row(y)
            lut = [round(value * gain) for gain in gains for value in range(256)]
            result.paste(image.crop((0, y, image.width, y + 1)).point(lut), (0, y))
        return result

    def backdrop_gains(y):
        if y < 130:
            return blend(header, rails, (y - 97) / 33)
        if y < 445:
            return blend(rails, footer, (y - 375) / 40)
        return blend(footer, base, (y - 445) / 10)

    sheet = Image.new("RGB", (640, 480 + 2 * strip.height + control_height))
    sheet.paste(grade(frame, backdrop_gains), (0, 0))
    sheet.paste(grade(active_strip(267, 386), lambda y: backdrop_gains(y + 66)), (0, 480))
    sheet.paste(grade(active_strip(406, 526), lambda y: backdrop_gains(y + 66)), (0, 480 + strip.height))
    sheet.paste(grade(control, lambda _: rails), (0, 480 + 2 * strip.height))
    indexed = sheet.quantize(colors=64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    palette = bytes(indexed.getpalette()[:64 * 3])
    return palette + zlib.compress(indexed.tobytes(), level=9)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--embed", action="store_true", help="Embed the prepared binary art in a C++ include")
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.embed:
        asset = args.source.read_bytes()
        header = "// Generated by tools/generate_settings_art.py --embed.\n"
        header += emit_array("settings_art_palette", asset[:64 * 3], 12) + "\n"
        header += emit_array("settings_art_pixels", asset[64 * 3:], 16)
        args.output.write_text(header, encoding="utf-8", newline="\n")
    else:
        args.output.write_bytes(generate(args.source))


if __name__ == "__main__":
    main()

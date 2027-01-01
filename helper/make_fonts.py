"""Writes font_data.h: the screens' letters and icons as 16-level masks.

Run:  python make_fonts.py FONT_FOLDER      (needs Pillow)
FONT_FOLDER holds TitilliumWeb-Light/Regular/SemiBold/Bold.ttf (SIL Open Font License, see
fonts/OFL-TitilliumWeb.txt).
"""

from __future__ import annotations

import os
import sys
from collections.abc import Callable
from typing import Final

from PIL import Image, ImageDraw, ImageFont

Point = tuple[float, float]
DrawFn = Callable[[ImageDraw.ImageDraw, int], None]
GlyphRow = tuple[int, int, int, int, int, int, float]
FontRow = tuple[str, int, int]
IconRow = tuple[str, int, int, int]

SUPERSAMPLE_FACTOR: Final[int] = 4
BYTES_PER_ROW: Final[int] = 32
FONTS: Final[tuple[tuple[str, str, int, str], ...]] = (  # id, weight, pixel size, characters
    ("LABEL", "SemiBold", 13, "all"),
    ("SMALL", "Regular", 13, "all"),
    ("KEY", "Regular", 15, "all"),
    ("NAME", "SemiBold", 15, "all"),
    ("BADGE", "Bold", 13, "ascii"),
    ("VALUE", "Regular", 20, "all"),
    ("VALUE_S", "Regular", 17, "all"),
    ("TRACK", "Regular", 24, "all"),
    ("NUMBER", "Light", 26, "ascii"),
    ("BIG", "Light", 34, "digits"),
    ("HUGE", "Light", 46, "digits"),
    ("IDLE", "Light", 104, "digits"),
    ("IDLE_M", "Light", 58, "digits"),
    ("IDLE_T", "SemiBold", 34, "all"),
)
SETS: Final[dict[str, str]] = {
    "digits": " -.0123456789:",
    "ascii": "".join(map(chr, range(32, 127))),
    "all": "".join(map(chr, list(range(32, 127)) + list(range(161, 256)))),
}


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


invariant(SUPERSAMPLE_FACTOR >= 1, "SUPERSAMPLE_FACTOR must be at least 1")
invariant(BYTES_PER_ROW > 0, "BYTES_PER_ROW must be positive")
invariant(len(FONTS) > 0, "FONTS must be non-empty")


def mask(width: int, height: int, draw: DrawFn) -> Image.Image:
    """Render an antialiased grayscale mask by supersampling."""
    invariant(width > 0, "mask width must be positive")
    invariant(height > 0, "mask height must be positive")
    scale = SUPERSAMPLE_FACTOR
    canvas = Image.new("L", (width * scale, height * scale), 0)
    draw(ImageDraw.Draw(canvas), scale)
    return canvas.resize((width, height), Image.Resampling.LANCZOS)


def poly(*points: Point) -> DrawFn:
    """Return a draw callback that fills a polygon scaled by the supersample factor."""
    invariant(len(points) >= 3, "polygon requires at least 3 points")

    def _draw_polygon(draw: ImageDraw.ImageDraw, scale: int) -> None:
        scaled = [(x * scale, y * scale) for x, y in points]
        draw.polygon(scaled, fill=255)

    return _draw_polygon


def draw_dot(draw: ImageDraw.ImageDraw, scale: int) -> None:
    """Draw a circular dot icon."""
    invariant(scale > 0, "scale must be positive")
    draw.ellipse((scale, scale, 9 * scale, 9 * scale), fill=255)


def check(draw: ImageDraw.ImageDraw, scale: int) -> None:
    """Draw a checkmark icon."""
    invariant(scale > 0, "scale must be positive")
    points = [(scale, 6 * scale), (5 * scale, 10 * scale), (12 * scale, 2 * scale)]
    draw.line(points, fill=255, width=int(1.8 * scale), joint="curve")


def clock(draw: ImageDraw.ImageDraw, scale: int) -> None:
    """Draw a clock icon."""
    invariant(scale > 0, "scale must be positive")
    draw.ellipse((0, 0, 18 * scale - 1, 18 * scale - 1), fill=255)
    hands = [(5 * scale, 8 * scale), (9 * scale, 12 * scale), (13 * scale, 5 * scale)]
    draw.line(hands, fill=0, width=int(2.2 * scale), joint="curve")


def loop(draw: ImageDraw.ImageDraw, scale: int) -> None:
    """Draw a loop arrow icon."""
    invariant(scale > 0, "scale must be positive")
    draw.rounded_rectangle(
        (scale, 3 * scale, 19 * scale, 13 * scale),
        5 * scale,
        outline=255,
        width=int(1.6 * scale),
    )
    draw.rectangle((9 * scale, 10 * scale, 14 * scale, 15 * scale), fill=0)
    arrow_head = [(14 * scale, 9 * scale), (14 * scale, 16 * scale), (9 * scale, 12.5 * scale)]
    draw.polygon(arrow_head, fill=255)


def build_icons() -> list[tuple[str, Image.Image]]:
    """Build all vector icons as grayscale masks."""
    return [
        ("PLAY", mask(11, 13, poly((1, 0), (1, 12), (10, 6)))),
        ("DOT", mask(10, 10, draw_dot)),
        ("CHECK", mask(13, 12, check)),
        ("CLOCK", mask(18, 18, clock)),
        ("LOOP", mask(20, 17, loop)),
        ("CAP", mask(10, 10, poly((0, 5), (4, 0), (10, 0), (10, 10), (4, 10)))),
        ("ARROW", mask(6, 8, poly((0, 0), (0, 8), (6, 4)))),
        ("CORNER", mask(7, 7, poly((0, 0), (7, 0), (7, 7)))),
    ]


def add_mask(pixels: list[int], image: Image.Image) -> int:
    """Store a 4-bit-per-pixel mask in pixels and return its starting byte offset."""
    invariant(image.width > 0, "mask image width must be positive")
    invariant(image.height > 0, "mask image height must be positive")
    start = len(pixels)
    levels = [(value * 15 + 127) // 255 for value in image.tobytes()]
    levels += [0] * (len(levels) % 2)
    pixels.extend(high << 4 | low for high, low in zip(levels[::2], levels[1::2], strict=True))
    invariant(len(pixels) > start, "mask must append at least one byte")
    return start


def collect_fonts(font_dir: str, pixels: list[int]) -> tuple[list[GlyphRow], list[FontRow]]:
    """Rasterize all configured font sizes and append their masks to pixels."""
    invariant(len(font_dir) > 0, "font_dir must be non-empty")
    glyphs: list[GlyphRow] = []
    fonts: list[FontRow] = []
    for name, weight, size, chars in FONTS:
        invariant(chars in SETS, f"unknown character set: {chars}")
        font_path = os.path.join(font_dir, "TitilliumWeb-%s.ttf" % weight)
        font = ImageFont.truetype(font_path, size, layout_engine=ImageFont.Layout.BASIC)
        first_glyph = len(glyphs)
        for char in SETS[chars]:
            glyph_mask, (left, top) = font.getmask2(char, "L", anchor="ls")
            width, height = glyph_mask.size
            image = (
                Image.frombytes("L", (width, height), bytes(glyph_mask))
                if width and height
                else None
            )
            box = image.getbbox() if image is not None else None
            if box is not None and image is not None:
                cropped = image.crop(box)
                glyphs.append(
                    (
                        ord(char),
                        add_mask(pixels, cropped),
                        cropped.width,
                        cropped.height,
                        left + box[0],
                        top + box[1],
                        font.getlength(char),
                    )
                )
            else:
                glyphs.append((ord(char), 0, 0, 0, 0, 0, font.getlength(char)))
        fonts.append((name, first_glyph, len(glyphs) - first_glyph))
    return glyphs, fonts


def write_header(
    *,
    out_path: str,
    glyphs: list[GlyphRow],
    fonts: list[FontRow],
    icons: list[IconRow],
    pixels: list[int],
) -> None:
    """Write the generated C header file font_data.h."""
    invariant(len(fonts) == len(FONTS), "font table count mismatch")
    invariant(len(pixels) > 0, "pixel mask table must be non-empty")
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        out.write(
            "// Written by make_fonts.py. Letters: Titillium Web, SIL Open Font License 1.1.\n"
        )
        out.write("enum { %s, FONT_COUNT };\n" % ", ".join("F_" + f[0] for f in fonts))
        out.write("enum { %s };\n" % ", ".join("I_" + i[0] for i in icons))
        out.write("// character, first byte of its mask, width, height, left, top, advance\n")
        glyph_lines = "\n".join("{%d,%d,%d,%d,%d,%d,%d}," % (*g[:6], round(g[6])) for g in glyphs)
        out.write("static const Glyph glyphs[] = {\n%s\n};\n" % glyph_lines)
        font_lines = "\n".join("{%d,%d},  // %s" % (*f[1:], f[0]) for f in fonts)
        out.write("static const Font fonts[] = {\n%s\n};\n" % font_lines)
        icon_lines = "\n".join("{%d,%d,%d},  // %s" % (*i[1:], i[0]) for i in icons)
        out.write("static const Icon icons[] = {\n%s\n};\n" % icon_lines)
        out.write("static const unsigned char pixels[] = {\n")
        for index in range(0, len(pixels), BYTES_PER_ROW):
            out.write(",".join(map(str, pixels[index : index + BYTES_PER_ROW])) + ",\n")
        out.write("};\n")


def main() -> None:
    """Generate helper/font_data.h from the TTF files in sys.argv[1]."""
    if len(sys.argv) < 2:
        sys.exit("Usage: python make_fonts.py FONT_FOLDER")
    pixels: list[int] = []  # two pixels to a byte, each mask starts on a new byte
    glyphs, fonts = collect_fonts(sys.argv[1], pixels)
    icons: list[IconRow] = [
        (name, add_mask(pixels, image), image.width, image.height) for name, image in build_icons()
    ]
    out_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "font_data.h")
    write_header(
        out_path=out_path,
        glyphs=glyphs,
        fonts=fonts,
        icons=icons,
        pixels=pixels,
    )
    print(len(glyphs), "glyphs,", len(pixels), "bytes of masks")


if __name__ == "__main__":
    main()

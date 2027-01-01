#!/usr/bin/env python3
"""Builds the S61 MK2 for MPC user manual: manual/S61-MK2-for-MPC-Manual.html and .pdf.

    python tools/make_manual.py [--html-only] [--browser PATH]

Needs Pillow, and Chrome, Edge or Chromium for the PDF. Everything else is in the repository:

    manual/manual.md     the text
    manual/manual.css    the look
    manual/img/scr-*.png the pages of the S61's two screens, 960 x 272 pixels, as drawn
    manual/fonts/        Titillium Web (SIL Open Font License), the font of the screens

The text is Markdown with a few additions:

    # id | Title | Summary      a chapter
    ## Heading {#id}            a heading that {p:id} can point to
    [[Rec]]                     a button of the S61
    {p:id}                      "page N" of a chapter or heading
    @screen key | caption       the picture manual/img/scr-key.png. Lines that follow it and
    @c 1 120 40 | text          put a numbered mark at pixel 120, 40 and the text under it
    @fig name | caption         a drawing made by this script
    @cols ... @endcols          two columns
    @break                      a new page
    {cols: 30 70}               the column widths of the next table, in percent
    > TIP | text                a box. NOTE works the same way

The script stops when the text names a picture, a drawing, a page or a button that does not
exist, or when it misses a Setup option of helper/app/app_options.c. It warns about sentences
that look passive, about "not X but Y" turns and about paragraphs of more than three sentences.
"""

from __future__ import annotations

import argparse
import base64
import contextlib
import html
import io
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Callable, Sequence
from typing import Final, NoReturn

HERE: Final[str] = os.path.dirname(os.path.abspath(__file__))
PROJECT: Final[str] = os.path.dirname(HERE)
MANUAL: Final[str] = os.path.join(PROJECT, "manual")
IMG: Final[str] = os.path.join(MANUAL, "img")
OUT_HTML: Final[str] = os.path.join(MANUAL, "S61-MK2-for-MPC-Manual.html")
OUT_PDF: Final[str] = os.path.join(MANUAL, "S61-MK2-for-MPC-Manual.pdf")
TITLE: Final[str] = "S61 and S49 MK2 for MPC User Manual"
AUTHOR: Final[str] = "anthonytheinventor"
DATE: Final[str] = "December 29, 2026"

SCREEN_WIDTH_PX: Final[int] = 960
SCREEN_HALF_WIDTH_PX: Final[int] = 480
SCREEN_HEIGHT_PX: Final[int] = 272
PDF_TIMEOUT_SECONDS: Final[int] = 300
PDF_MIN_BYTES: Final[int] = 1000
PDF_PASSES_MAX: Final[int] = 3
PDF_NODES_MAX: Final[int] = 100_000

TRACKS: Final[tuple[str, ...]] = (
    "#ff0000",
    "#ffd700",
    "#00ff80",
    "#00aaff",
    "#6040ff",
    "#ff00c0",
    "#ff8000",
    "#a0ff20",
)  # the song's eight tracks
LAV: Final[str] = "#c6cbe8"
DARK: Final[str] = "#14161c"
RED: Final[str] = "#e3234a"
GREEN: Final[str] = "#1fdd77"
YELLOW: Final[str] = "#ffd21e"
PANEL: Final[str] = "#171a20"
PANEL2: Final[str] = "#1f232b"
LINE: Final[str] = "#2c313b"
LINE2: Final[str] = "#3b414d"
TEXT: Final[str] = "#dfe3ea"
SOFT: Final[str] = "#a9b0bd"
QUIET: Final[str] = "#7d8594"
BUTTONS: Final[tuple[str, ...]] = (
    "Shift",
    "Scale",
    "Arp",
    "Undo",
    "Quantize",
    "Auto",
    "Loop",
    "Metro",
    "Tempo",
    "Play",
    "Rec",
    "Stop",
    "M",
    "S",
    "Preset",
    "Page",
    "Scene",
    "Pattern",
    "Track",
    "Key Mode",
    "Clear",
    "Browser",
    "Plug-in",
    "Mixer",
    "Instance",
    "MIDI",
    "Setup",
    "Fixed Vel",
    *(f"F{i}" for i in range(1, 9)),
)

WARNINGS: list[str] = []


class InvariantError(RuntimeError):
    """Raised on programmer errors (broken invariants). Never catch broadly."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer errors. Cannot be stripped by python -O."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


invariant(len(TRACKS) == 8, "TRACKS must define 8 track colors")
invariant(SCREEN_HALF_WIDTH_PX * 2 == SCREEN_WIDTH_PX, "screen width must equal two halves")
invariant(PDF_TIMEOUT_SECONDS > 0, "PDF_TIMEOUT_SECONDS must be positive")
invariant(PDF_PASSES_MAX > 0, "PDF_PASSES_MAX must be positive")


def warn(msg: str) -> None:
    """Record and print a non-fatal manual build warning."""
    WARNINGS.append(msg)
    print("make_manual: warning: " + msg)


def die(msgs: str | Sequence[str]) -> NoReturn:
    """Print one or more fatal errors to stderr and exit with status 1."""
    items = [msgs] if isinstance(msgs, str) else msgs
    for msg in items:
        print("make_manual: error: " + msg, file=sys.stderr)
    sys.exit(1)


def read(path: str) -> str:
    """Read a UTF-8 text file."""
    invariant(len(path) > 0, "path must be non-empty")
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def esc(text: str) -> str:
    """Escape text for HTML and SVG content."""
    return html.escape(text, quote=True)


def b64(path: str) -> str:
    """Read a binary file and return its ASCII base64 representation."""
    invariant(len(path) > 0, "path must be non-empty")
    with open(path, "rb") as handle:
        return base64.b64encode(handle.read()).decode("ascii")


# --------------------------------------------------------------------------------------------
# Pictures of the screens
# --------------------------------------------------------------------------------------------
_halves: dict[tuple[str, int], list[str]] = {}
USED: set[str] = set()


def screen_halves(key: str, scale: int = 2) -> list[str]:
    """The left and right screens of manual/img/scr-key.png as pixel-enlarged data URIs."""
    invariant(len(key) > 0, "screen key must be non-empty")
    invariant(scale >= 1, "scale must be at least 1")
    if (key, scale) not in _halves:
        from PIL import Image

        path = os.path.join(IMG, "scr-%s.png" % key)
        if not os.path.isfile(path):
            die("manual.md: no picture manual/img/scr-%s.png" % key)
        im = Image.open(path).convert("RGB")
        if im.size != (SCREEN_WIDTH_PX, SCREEN_HEIGHT_PX):
            die("scr-%s.png is %d x %d, not 960 x 272" % (key, *im.size))
        out: list[str] = []
        for x in (0, SCREEN_HALF_WIDTH_PX):
            half = im.crop((x, 0, x + SCREEN_HALF_WIDTH_PX, SCREEN_HEIGHT_PX))
            if scale != 1:
                half = half.resize(
                    (SCREEN_HALF_WIDTH_PX * scale, SCREEN_HEIGHT_PX * scale),
                    Image.Resampling.NEAREST,
                )
            buf = io.BytesIO()
            half.save(buf, "PNG", optimize=True)
            encoded = base64.b64encode(buf.getvalue()).decode("ascii")
            out.append("data:image/png;base64," + encoded)
        _halves[(key, scale)] = out
    USED.add(key)
    return _halves[(key, scale)]


def screens_html(key: str, marks: Sequence[tuple[int, int, int]] = ()) -> str:
    """Render a dual-screen screenshot block with optional numbered callout marks."""
    left, right = screen_halves(key)
    sides = ["", ""]
    for n, x, y in marks:
        side = 0 if x <= SCREEN_HALF_WIDTH_PX else 1
        left_pct = (x - SCREEN_HALF_WIDTH_PX * side) / 4.8
        top_pct = y / 2.72
        sides[side] += '<span class="mk" style="left:%.2f%%;top:%.2f%%">%d</span>' % (
            left_pct,
            top_pct,
            n,
        )
    return (
        '<div class="screens">'
        '<div class="scr"><img src="%s" alt="">%s</div>'
        '<div class="scr"><img src="%s" alt="">%s</div>'
        "</div>"
    ) % (left, sides[0], right, sides[1])


# --------------------------------------------------------------------------------------------
# Drawings
# --------------------------------------------------------------------------------------------
def T(
    x: float,
    y: float,
    s: str,
    size: float = 2.6,
    fill: str = TEXT,
    anchor: str = "start",
    weight: int = 400,
    track: float = 0.0,
    extra: str = "",
) -> str:
    """Render an SVG text element."""
    return (
        '<text x="%.2f" y="%.2f" font-family="Titillium Web, sans-serif" '
        'font-size="%.2f" font-weight="%d" fill="%s" text-anchor="%s" '
        'letter-spacing="%.2f"%s>%s</text>'
    ) % (x, y, size, weight, fill, anchor, track, extra, esc(s))


def R(
    x: float,
    y: float,
    w: float,
    h: float,
    fill: str = "none",
    stroke: str = "none",
    sw: float = 0.2,
    rx: float = 0.6,
    extra: str = "",
) -> str:
    """Render an SVG rect element."""
    return (
        '<rect x="%.2f" y="%.2f" width="%.2f" height="%.2f" rx="%.2f" '
        'fill="%s" stroke="%s" stroke-width="%.2f"%s/>'
    ) % (x, y, w, h, rx, fill, stroke, sw, extra)


def mark(x: float, y: float, n: int, r: float = 2.3) -> str:
    """Render a numbered circular callout marker."""
    circle = '<circle cx="%.2f" cy="%.2f" r="%.2f" fill="%s" stroke="#000" stroke-width=".35"/>'
    return (circle % (x, y, r, LAV)) + T(x, y + r * 0.42, str(n), r * 1.25, DARK, "middle", 700)


def arrow(
    x1: float,
    y1: float,
    x2: float,
    y2: float,
    color: str = SOFT,
    w: float = 0.35,
) -> str:
    """Render a directional SVG arrow from (x1, y1) to (x2, y2)."""
    angle = math.atan2(y2 - y1, x2 - x1)
    head = 1.5
    points = [
        (x2, y2),
        (x2 - head * math.cos(angle - 0.45), y2 - head * math.sin(angle - 0.45)),
        (x2 - head * math.cos(angle + 0.45), y2 - head * math.sin(angle + 0.45)),
    ]
    line = '<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="%s" stroke-width="%.2f"/>' % (
        x1,
        y1,
        x2 - head * 0.7 * math.cos(angle),
        y2 - head * 0.7 * math.sin(angle),
        color,
        w,
    )
    poly_pts = " ".join("%.2f,%.2f" % pt for pt in points)
    return line + '<polygon points="%s" fill="%s"/>' % (poly_pts, color)


def keycap(x: float, y: float, s: str, size: float = 2.3, anchor: str = "start") -> str:
    """Render an SVG button keycap pill."""
    width = len(s) * size * 0.62 + 2.2
    x0 = x - (width if anchor == "end" else width / 2 if anchor == "middle" else 0)
    return R(x0, y - size * 1.05, width, size * 1.55, LAV, rx=0.5) + T(
        x0 + width / 2, y, s.upper(), size, DARK, "middle", 600, 0.08
    )


def svg(w: float, h: float, body: str, cls: str = "") -> str:
    """Wrap SVG elements in a root <svg> element."""
    invariant(w > 0, "svg width must be positive")
    invariant(h > 0, "svg height must be positive")
    cls_attr = ' class="%s"' % cls if cls else ""
    return '<svg viewBox="0 0 %g %g" xmlns="http://www.w3.org/2000/svg"%s>%s</svg>' % (
        w,
        h,
        cls_attr,
        body,
    )


def keys_svg(
    x0: float,
    y0: float,
    w: float,
    h: float,
    whites: int,
    lights: dict[int, tuple[str, str]] | None = None,
    ly: float | None = None,
) -> str:
    """A row of piano keys starting on C, with optional lights {key_index: (color, shape)}."""
    invariant(whites > 0, "whites must be positive")
    invariant(w > 0 and h > 0, "piano key dimensions must be positive")
    out: list[str] = [R(x0, y0, w, h, "#e9ebf0", rx=0.4)]
    white_w = w / whites
    for i in range(1, whites):
        lx = x0 + i * white_w
        out.append(
            '<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="#8a8f99" stroke-width=".18"/>'
            % (lx, y0, lx, y0 + h)
        )
    pos: dict[int, float] = {}  # chromatic index -> center x
    n = 0
    for i in range(whites):
        pos[n] = x0 + (i + 0.5) * white_w
        n += 1
        if i % 7 in (0, 1, 3, 4, 5) and i < whites - 1:
            bx = x0 + (i + 1) * white_w
            out.append(R(bx - white_w * 0.29, y0, white_w * 0.58, h * 0.6, "#101114", rx=0.25))
            pos[n] = bx
            n += 1
    for key_idx, (color, shape) in (lights or {}).items():
        if key_idx in pos:
            x, y = pos[key_idx], (y0 - 1.7 if ly is None else ly)
            if shape == "diamond":
                out.append(
                    '<path d="M%.2f %.2f l1.1 1.1 l-1.1 1.1 l-1.1 -1.1z" fill="%s"/>'
                    % (x, y - 1.1, color)
                )
            elif shape == "ring":
                out.append(
                    '<circle cx="%.2f" cy="%.2f" r=".8" fill="none" stroke="%s" '
                    'stroke-width=".4"/>' % (x, y, color)
                )
            elif shape == "bar":
                out.append(R(x - white_w * 0.36, y - 0.45, white_w * 0.72, 0.9, color, rx=0.2))
            else:
                out.append('<circle cx="%.2f" cy="%.2f" r=".95" fill="%s"/>' % (x, y, color))
    return "".join(out)


def _kb_btn(x: float, y: float, w: float, s: str, h: float = 5.4, size: float = 2.0) -> str:
    """Render a button on the S61 top-down keyboard diagram."""
    return R(x, y, w, h, "#262a33", LINE2, 0.18, 0.7) + T(
        x + w / 2, y + h / 2 + size * 0.36, s, size, "#e3e6ec", "middle", 600, 0.03
    )


def _kb_tri(x: float, y: float, dx: float, dy: float) -> str:
    """Render a directional triangle on a preset/page button."""
    return '<polygon points="%.2f,%.2f %.2f,%.2f %.2f,%.2f" fill="#e3e6ec"/>' % (
        x + dx * 1.0,
        y + dy * 1.0,
        x - dx * 0.8 + dy * 1.0,
        y - dy * 0.8 + dx * 1.0,
        x - dx * 0.8 - dy * 1.0,
        y - dy * 0.8 - dx * 1.0,
    )


def _keyboard_left_controls_svg() -> list[str]:
    """Render sections 1 through 5 of the S61 MK2 top panel (left buttons)."""
    out: list[str] = []
    # 1 and 2: edit buttons and transport
    left_rows = (
        ("SHIFT", "SCALE", "ARP"),
        ("UNDO", "QUANTIZE", "AUTO"),
        ("LOOP", "METRO", "TEMPO"),
        ("PLAY", "REC", "STOP"),
    )
    row_ys = (8, 14.4, 27, 33.4)
    for row_idx, row in enumerate(left_rows):
        for col_idx, label in enumerate(row):
            out.append(_kb_btn(6 + col_idx * 12.2, row_ys[row_idx], 11.6, label))
    # 3 and 4: mute, solo, presets, pages
    out.append(_kb_btn(44.6, 8, 5.5, "M") + _kb_btn(50.7, 8, 5.5, "S"))
    preset_lbl = "PRESET\u00a0\u00a0\u00a0\u00a0\u00a0"
    out.append(
        _kb_btn(44.6, 16, 11.6, preset_lbl)
        + _kb_tri(54, 18.7, 0, -1)
        + _kb_btn(44.6, 22.2, 11.6, preset_lbl)
        + _kb_tri(54, 24.9, 0, 1)
    )
    out.append(T(50.4, 31.9, "PAGE", 1.8, SOFT, "middle", 600, 0.1))
    out.append(
        _kb_btn(44.6, 33.4, 5.5, "")
        + _kb_tri(47.35, 36.1, -1, 0)
        + _kb_btn(50.7, 33.4, 5.5, "")
        + _kb_tri(53.45, 36.1, 1, 0)
    )
    # 5: the mode buttons
    for row_idx, label in enumerate(("SCENE", "PATTERN", "TRACK", "KEY MODE", "CLEAR")):
        out.append(_kb_btn(58.6, 8 + row_idx * 6.35, 12.6, label))
    return out


def _keyboard_center_right_controls_svg() -> list[str]:
    """Render sections 6 through 13 of the S61 MK2 top panel (screens, knobs, wheels)."""
    out: list[str] = []
    # 6, 7, 8: F1-F8, the screens, the knobs
    cx, cw = 74.4, 59.0
    sw = (cw - 1.6) / 2
    sh = sw * SCREEN_HEIGHT_PX / SCREEN_HALF_WIDTH_PX
    out.append(R(cx - 1, 14.2, cw + 2, sh + 2, "#000", rx=0.8))
    left, right = screen_halves("clips", 1)
    out.append(
        '<image href="%s" x="%.2f" y="15.2" width="%.2f" height="%.2f"/>' % (left, cx, sw, sh)
    )
    out.append(
        '<image href="%s" x="%.2f" y="15.2" width="%.2f" height="%.2f"/>'
        % (right, cx + sw + 1.6, sw, sh)
    )
    for i in range(8):
        x = cx + (i // 4) * (sw + 1.6) + (i % 4 + 0.5) * sw / 4
        out.append(
            R(x - 3.2, 8, 6.4, 3.8, "#262a33", LINE2, 0.18, 0.6)
            + T(x, 10.7, "F%d" % (i + 1), 2.0, "#e3e6ec", "middle", 600)
        )
        out.append(
            '<circle cx="%.2f" cy="45" r="3.1" fill="#262a33" stroke="%s" stroke-width=".2"/>'
            '<circle cx="%.2f" cy="45" r="2.1" fill="#343944"/>' % (x, LINE2, x)
        )
        out.append(
            '<line x1="%.2f" y1="43" x2="%.2f" y2="44.3" stroke="#e3e6ec" stroke-width=".35"/>'
            % (x, x)
        )
    # 9 and 10: the right block and the encoder
    for row_idx, row in enumerate((("BROWSER", "PLUG-IN", "MIXER"), ("INSTANCE", "MIDI", "SETUP"))):
        for col_idx, label in enumerate(row):
            out.append(_kb_btn(136.2 + col_idx * 12.4, 8 + row_idx * 6.4, 11.8, label))
    ex, ey = 154.5, 38
    out.append(
        '<circle cx="%.2f" cy="%.2f" r="8.6" fill="#262a33" stroke="%s" stroke-width=".25"/>'
        '<circle cx="%.2f" cy="%.2f" r="6" fill="#343944" stroke="%s" stroke-width=".2"/>'
        % (ex, ey, LINE2, ex, ey, LINE2)
    )
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        out.append(R(ex + dx * 7.3 - 0.65, ey + dy * 7.3 - 0.65, 1.3, 1.3, "#fff", rx=0.3))
    # 11, 12, 13: left of the keys
    for col_idx, label in enumerate(("FIXED VEL", "OCTAVE -", "OCTAVE +")):
        out.append(_kb_btn(6 + col_idx * 12.2, 59.5, 11.6, label, 4.6, 1.8))
    for x in (9.5, 24):
        out.append(
            R(x, 67.5, 8, 21, "#0b0c0f", LINE2, 0.2, 1.2)
            + R(x + 1.3, 73.5, 5.4, 9, "#2b3039", rx=0.8)
        )
    out.append(R(6, 92.5, 35.8, 4.6, "#0b0c0f", LINE2, 0.2, 1))
    for i in range(14):
        dot_color = "#fff" if i < 6 else "#4a505c"
        out.append('<circle cx="%.2f" cy="94.8" r=".45" fill="%s"/>' % (8.6 + i * 2.35, dot_color))
    return out


def keyboard_svg(numbers: bool = True) -> str:
    """The S61 MK2 from above: a plan of the controls, drawn for this manual."""
    width, height = 178.0, 104.0
    out = [
        R(0, 0, width, height, "#111317", LINE2, 0.3, 2.4),
        R(3, 3, width - 6, 53, "#16181d", "none", 0, 1.6),
    ]
    out.extend(_keyboard_left_controls_svg())
    out.extend(_keyboard_center_right_controls_svg())
    # 14: the keys and their lights, in C minor with a chord held
    lights: dict[int, tuple[str, str]] = {}
    for k in range(61):
        if k % 12 == 0:
            lights[k] = (RED, "bar")
        elif k in (27, 31, 34):
            lights[k] = (GREEN, "bar")
        elif k % 12 in (2, 3, 5, 7, 8, 10):
            lights[k] = (YELLOW, "bar")
    out.append(R(46, 59.4, 129, 2.6, "#0b0c0f", rx=0.3))
    out.append(keys_svg(46, 64, 129, height - 64, 36, lights, 60.7))
    if numbers:
        callouts = (
            (1, 3.2, 11),
            (2, 3.2, 30),
            (3, 50.4, 5.2),
            (4, 42, 26),
            (5, 64.9, 5.2),
            (6, 103.9, 5),
            (7, 103.9, 30.5),
            (8, 103.9, 51),
            (9, 154.6, 5.2),
            (10, 166.6, 38),
            (11, 43.6, 57.6),
            (12, 5, 78),
            (13, 44.4, 94.8),
            (14, 110.5, 80),
        )
        for n, x, y in callouts:
            out.append(mark(x, y, n))
    return svg(width, height, "".join(out))


def encoder_svg() -> str:
    """Render the two-mode 4-D encoder diagram (white vs red lights)."""
    width, height = 178.0, 50.0
    out: list[str] = []
    cards = (
        (
            "WHITE LIGHTS",
            "The encoder works the page on the keyboard.",
            "#ffffff",
            (
                ("TURN", "Move the white frame, or change the framed field"),
                ("PUSH", "Open, pick, or confirm"),
                ("TILT", "Go where a light is bright. A dim light leads nowhere"),
            ),
        ),
        (
            "RED LIGHTS",
            "The encoder works the MPC.",
            RED,
            (
                ("TURN", "The MPC's data wheel"),
                ("PUSH", "The push of the data wheel"),
                ("TILT", "The MPC's cursor keys"),
            ),
        ),
    )
    for i, (title, sub, color, lines) in enumerate(cards):
        x0 = i * 90.5
        out.append(R(x0, 0, 87.5, height, PANEL, rx=1.4) + R(x0, 0, 87.5, 1.1, color, rx=0))
        out.append(T(x0 + 5, 8.6, title, 3.6, "#fff", weight=700, track=0.3))
        out.append(T(x0 + 5, 13.6, sub, 3.0, SOFT))
        ex, ey = x0 + 17, 32
        out.append(
            '<circle cx="%.2f" cy="%.2f" r="10.5" fill="#262a33" stroke="%s" stroke-width=".3"/>'
            '<circle cx="%.2f" cy="%.2f" r="7.2" fill="#343944" stroke="%s" stroke-width=".25"/>'
            % (ex, ey, LINE2, ex, ey, LINE2)
        )
        for j, (dx, dy) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):
            px, py = ex + dx * 8.85, ey + dy * 8.85
            if i == 0:
                bright = j != 3
                fill = "#fff" if bright else "none"
                stroke = "#fff" if bright else "#8a8f99"
                out.append(R(px - 1, py - 1, 2, 2, fill, stroke, 0.3, 0.4))
            else:
                out.append(
                    '<path d="M%.2f %.2f l1.35 1.35 l-1.35 1.35 l-1.35 -1.35z" fill="%s"/>'
                    % (px, py - 1.35, RED)
                )
        if i == 0:
            out.append(
                R(ex - 4.2, ey - 2.2, 8.4, 4.4, "none", "#fff", 0.4, 0.6)
                + T(ex, ey + 0.8, "FRAME", 2.0, "#fff", "middle", 600, 0.1)
            )
        else:
            out.append(T(ex, ey + 0.9, "MPC", 2.3, "#fff", "middle", 600, 0.1))
        for j, (k, v) in enumerate(lines):
            y = 23.4 + j * 8.2
            out.append(T(x0 + 32, y, k, 2.5, SOFT, weight=600, track=0.25))
            line, rows = "", []
            for wd in v.split(" "):
                if len(line) + len(wd) > 31:
                    rows.append(line.strip())
                    line = ""
                line += wd + " "
            rows.append(line.strip())
            for r, text in enumerate(rows):
                out.append(T(x0 + 42, y + r * 3.7, text, 3.0, TEXT))
    return svg(width, height, "".join(out))


def _structure_clips_svg(height: float, names: Sequence[str]) -> list[str]:
    """Render the CLIPS panel of the song structure diagram."""
    out = [
        R(0, 0, 52, height, PANEL, rx=1.4)
        + T(4, 8, "CLIPS", 3.6, "#fff", weight=700, track=0.3)
        + keycap(48, 7.7, "Shift + Scene", 2.3, "end"),
        T(4, 13.6, "Loops in rows", 3.0, SOFT),
    ]
    for r in range(5):
        for c in range(5):
            if (r * 3 + c) % 7 == 5:
                continue
            opacity = ' opacity="%s"' % ("1" if r == 1 else ".45")
            out.append(R(4 + c * 6.4, 19 + r * 6.4, 5.8, 5.2, TRACKS[c], rx=0.5, extra=opacity))
        out.append(
            T(
                38,
                22.9 + r * 6.4,
                names[r],
                2.9,
                "#fff" if r == 1 else SOFT,
                weight=600 if r == 1 else 400,
            )
        )
    out.append(R(3.2, 24.7, 45.6, 6.6, "none", "#fff", 0.4, 0.8))
    out.append(
        T(4, 57.5, "F1–F8 launch the clips", 3.0, TEXT)
        + T(4, 62, "of the outlined row.", 3.0, TEXT)
    )
    return out


def _structure_sequences_svg(x0: float, height: float, names: Sequence[str]) -> list[str]:
    """Render the SEQUENCES and arrangement panel of the song structure diagram."""
    out = [
        R(x0, 0, 66, height, PANEL, rx=1.4)
        + T(x0 + 4, 8, "SEQUENCES", 3.6, "#fff", weight=700, track=0.3)
        + keycap(x0 + 62, 7.7, "Instance", 2.3, "end"),
        T(x0 + 4, 13.6, "The parts of the song", 3.0, SOFT),
    ]
    for i in range(5):
        cur = i == 1
        out.append(
            R(
                x0 + 4 + i * 11.8,
                18,
                11,
                9.6,
                "#2a2f39" if cur else PANEL2,
                "#fff" if cur else "none",
                0.4,
                0.7,
            )
        )
        out.append(
            T(x0 + 5 + i * 11.8, 22, str(i + 1), 2.6, "#fff", weight=600)
            + T(x0 + 5 + i * 11.8, 25.8, names[i], 2.6, TEXT)
        )
    out.append(
        '<path d="M%.2f 27.6 v3.4" stroke="#fff" stroke-width=".4" fill="none"/>' % (x0 + 21.3)
    )
    out.append(R(x0 + 4, 31, 58, 23.5, "#0b0c0f", "#fff", 0.3, 0.8))
    out.append(
        T(x0 + 6, 35.6, "ARRANGEMENT OF VERSE", 2.4, SOFT, weight=600, track=0.2)
        + keycap(x0 + 60.4, 35.7, "Scene", 2.2, "end")
    )
    for t, (a, b) in enumerate(((0, 8), (0, 8), (0, 4), (4, 8), (2, 6))):
        out.append(R(x0 + 6 + a * 6.75, 38.8 + t * 3, (b - a) * 6.75 - 0.6, 2, TRACKS[t], rx=0.3))
    for b in range(9):
        bx = x0 + 5.7 + b * 6.75
        out.append(
            '<line x1="%.2f" y1="38" x2="%.2f" y2="53.4" stroke="#3b414d" stroke-width=".15"/>'
            % (bx, bx)
        )
    out.append(
        T(x0 + 4, 60, "Each sequence has a timeline:", 3.0, TEXT)
        + T(x0 + 4, 64.5, "a lane for each track, bar by bar.", 3.0, TEXT)
    )
    return out


def _structure_song_svg(x1: float, height: float) -> list[str]:
    """Render the SONG panel of the song structure diagram."""
    out = [
        R(x1, 0, 52, height, PANEL, rx=1.4)
        + T(x1 + 4, 8, "SONG", 3.6, "#fff", weight=700, track=0.3)
        + keycap(x1 + 48, 7.7, "Shift + Instance", 2.3, "end"),
        T(x1 + 4, 13.6, "Sequences in order", 3.0, SOFT),
    ]
    steps = (
        ("Intro", 1),
        ("Verse", 2),
        ("Chorus", 1),
        ("Verse", 1),
        ("Chorus", 2),
        ("Break", 1),
        ("Outro", 1),
    )
    for i, (name, repeats) in enumerate(steps):
        y = 18 + i * 5.3
        out.append(R(x1 + 4, y, 44, 4.5, PANEL2, rx=0.6))
        out.append(
            T(x1 + 6.4, y + 3.3, "%d" % (i + 1), 2.6, SOFT, weight=600)
            + T(x1 + 11, y + 3.3, name, 2.9, "#fff")
            + T(x1 + 46, y + 3.3, "x %d" % repeats, 2.7, LAV, "end", 600)
        )
    out.append(
        T(x1 + 4, 60, "Each step plays a sequence", 3.0, TEXT)
        + T(x1 + 4, 64.5, "as often as its number says.", 3.0, TEXT)
    )
    return out


def structure_svg() -> str:
    """Render the Clips -> Sequences -> Song structure diagram."""
    width, height = 178.0, 70.0
    names = ("Intro", "Verse", "Chorus", "Break", "Outro")
    out = _structure_clips_svg(height, names)
    out.extend(_structure_sequences_svg(56, height, names))
    out.extend(_structure_song_svg(126, height))
    out.append(arrow(52.3, 42, 59.6, 42, "#fff", 0.45) + arrow(122.3, 23, 129.6, 23, "#fff", 0.45))
    return svg(width, height, "".join(out))


def signal_svg() -> str:
    """Render the audio signal flow diagram for a track and sends/returns."""
    width, height = 178.0, 56.0
    out = [
        R(0, 0, width, height, PANEL, rx=1.4),
        R(4, 4, 122, 25, "none", LINE2, 0.3, 1.2)
        + T(7.5, 9.4, "ONE TRACK", 2.5, SOFT, weight=600, track=0.25),
    ]

    def box(x: float, y: float, w: float, title: str, sub: str, color: str = "#fff") -> str:
        return (
            R(x, y, w, 13, PANEL2, color, 0.35, 0.8)
            + T(x + w / 2, y + 5.6, title, 3.2, "#fff", "middle", 600)
            + T(x + w / 2, y + 10.2, sub, 2.8, SOFT, "middle")
        )

    out.append(box(8, 12.5, 34, "SOUND", "kit, instrument, input"))
    out.append(box(48, 12.5, 34, "EFFECTS 1–4", "Effects page"))
    out.append(box(88, 12.5, 34, "VOLUME, PAN", "Track and Mixer pages"))
    out.append(arrow(42, 19, 48, 19) + arrow(82, 19, 88, 19))
    out.append(box(140, 12.5, 34, "OUT 1/2", "or a submix, an output"))
    out.append(arrow(126, 19, 140, 19, "#fff", 0.45))
    out.append(box(48, 38.5, 34, "SENDS 1–4", "Mixer: the Send rows", LAV))
    out.append(box(88, 38.5, 34, "RETURNS 1–4", "four effects each", LAV))
    out.append(
        '<path d="M65 29 v5" stroke="%s" stroke-width=".4" fill="none"/>' % LAV
        + arrow(65, 33, 65, 38.5, LAV, 0.4)
    )
    out.append(arrow(82, 45, 88, 45, LAV, 0.4))
    out.append(
        '<path d="M122 45 h35 v-15" stroke="%s" stroke-width=".4" fill="none"/>' % LAV
        + arrow(157, 31, 157, 25.5, LAV, 0.4)
    )
    return svg(width, height, "".join(out))


def strip_svg() -> str:
    """Render the touch-strip modes diagram."""
    width, height = 178.0, 34.0
    out: list[str] = []
    cw = 56.4

    def card(i: int, title: str, sub: str) -> tuple[float, str]:
        x = i * (cw + 4.4)
        markup = (
            R(x, 0, cw, height, PANEL, rx=1.4)
            + T(x + 4, 7.6, title, 3.0, "#fff", weight=700, track=0.15)
            + T(x + 4, 12.6, sub, 2.9, SOFT)
        )
        return x, markup

    x, s = card(0, "DRUM TRACK: ROLL", "Repeats the pads you hold")
    out.append(s + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1))
    for j, div in enumerate(("1/8", "1/16", "1/32", "1/64")):
        zw = (cw - 8) / 4
        if j:
            lx = x + 4 + j * zw
            out.append(
                '<line x1="%.2f" y1="17.5" x2="%.2f" y2="22.9" stroke="%s" stroke-width=".25"/>'
                % (lx, lx, LINE2)
            )
        out.append(T(x + 4 + (j + 0.5) * zw, 28.8, div, 3.0, "#fff", "middle", 600))
    out.append('<circle cx="%.2f" cy="20.2" r="1.6" fill="#fff"/>' % (x + 4 + 1.5 * (cw - 8) / 4))
    x, s = card(1, "OTHER TRACKS: FADER", "Moves the knob you touched last")
    out.append(
        s
        + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1)
        + R(x + 4, 17.5, (cw - 8) * 0.62, 5.4, RED, rx=1)
    )
    out.append('<circle cx="%.2f" cy="20.2" r="1.6" fill="#fff"/>' % (x + 4 + (cw - 8) * 0.62))
    out.append(T(x + 4, 28.8, "low", 2.9, SOFT) + T(x + cw - 4, 28.8, "high", 2.9, SOFT, "end"))
    x, s = card(2, "WITH SHIFT: POSITION", "Moves the playhead")
    out.append(s + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1))
    out.append(R(x + 4 + (cw - 8) * 0.38 - 0.4, 16.4, 0.8, 7.6, GREEN, rx=0.2))
    out.append(T(x + 4, 28.8, "start", 2.9, SOFT) + T(x + cw - 4, 28.8, "end", 2.9, SOFT, "end"))
    return svg(width, height, "".join(out))


def keylights_svg() -> str:
    """Render the Light Guide key colors and legend diagram."""
    width, height = 178.0, 40.0
    lights: dict[int, tuple[str, str]] = {}
    for k in range(25):
        if k % 12 == 0:
            lights[k] = (RED, "diamond")
        elif k in (15, 19):
            lights[k] = (GREEN, "dot")
        elif k % 12 in (2, 3, 5, 7, 8, 10):
            lights[k] = (YELLOW, "ring")
    out = (
        R(0, 0, width, height, PANEL, rx=1.4)
        + R(5, 5.4, 100, 3.8, "#0b0c0f", rx=0.4)
        + keys_svg(5, 11, 100, 24, 15, lights, 7.3)
    )
    lx = 114
    legend = (
        (
            '<path d="M%.2f 8.3 l1.3 1.3 l-1.3 1.3 l-1.3 -1.3z" fill="%s"/>' % (lx, RED),
            "Red diamond",
            "The root of the scale",
        ),
        (
            '<circle cx="%.2f" cy="17.9" r=".85" fill="none" stroke="%s" stroke-width=".4"/>'
            % (lx, YELLOW),
            "Yellow ring",
            "A note of the scale",
        ),
        (
            '<circle cx="%.2f" cy="26.2" r="1.15" fill="%s"/>' % (lx, GREEN),
            "Green dot",
            "A note that sounds",
        ),
        ("", "No light", "A note outside the scale"),
    )
    for i, (shape, label, desc) in enumerate(legend):
        y = 10.7 + i * 8.3
        out += shape + T(lx + 4, y, label, 3.0, "#fff", weight=600) + T(lx + 27, y, desc, 3.0, SOFT)
    return svg(width, height, out)


def folder_html() -> str:
    """Render the installed folder tree HTML."""
    files = (
        "kompleteKontrolS61.ini",
        "kompleteKontrolS61.lua",
        "kompleteKontrolS61Controls.ini",
        "kompleteKontrolS61Controls.lua",
        "LICENSE",
        "OFL-TitilliumWeb.txt",
        "libs61launch.so",
        "s61helper",
    )
    file_divs = "".join('<div class="file">%s</div>' % f for f in files)
    return (
        '<div class="tree"><div class="dir">MPC Documents</div><div class="in">'
        '<div class="dir">Devices</div><div class="in">'
        '<div class="dir">Komplete-Kontrol-S61-MK2</div><div class="in">%s</div>'
        "</div></div></div>"
    ) % file_divs


def pagemap_html(book: Book) -> str:
    """Render the button-to-page reference card grid."""
    cards = (
        ("Track", "Track page", "The current track on the knobs", "Track View", "tracks", 0),
        ("Browser", "Sound list", "Again: the MPC's Browser", "Save the project", "sounds", 1),
        ("Plug-in", "Settings", "Plugin, sound, or effect", "Q-Links window", "plugin", 2),
        ("Mixer", "Mixer page", "With the MPC's Track Mixer", "Out 1/2, or Pad Mixer", "mixer", 3),
        ("Scene", "Arrange", "The timeline", "Clips", "arrange", 4),
        ("Pattern", "Notes", "With the MPC's Grid View", "Step Sequencer", "notes", 5),
        ("Instance", "Sequences", "With Next Sequence", "Song", "sequences", 6),
        ("MIDI", "Sampler", "The MPC's own page", "Sample Edit", "mpcpages", 7),
        ("Setup", "Options", "Seven tabs", "MPC Menu", "setup", 2),
    )
    out = [
        '<div class="map"><div class="card wide"><div><kbd>Page</kbd></div><div class="pages">'
        "<span>TRACK<i>Preset, volume, pan, monitor, sends</i></span>"
        "<span>EFFECTS<i>Four slots</i></span>"
        "<span>Q-LINKS 1-8<i>The first eight</i></span>"
        "<span>Q-LINKS 9-16<i>The other eight</i></span></div></div>"
    ]
    for key, to, sub, shift, ref, color_idx in cards:
        out.append(
            '<div class="card" style="--c:%s"><kbd>%s</kbd><div class="to">%s</div>'
            '<div class="sub">%s. %s</div>'
            '<div class="sh"><kbd>Shift</kbd> <b>%s</b></div></div>'
            % (TRACKS[color_idx], key, to, sub, book.pageref(ref).capitalize(), shift)
        )
    out.append("</div>")
    return "".join(out)


def _fig_keyboard(_book: Book) -> str:
    return keyboard_svg()


def _fig_encoder(_book: Book) -> str:
    return encoder_svg()


def _fig_structure(_book: Book) -> str:
    return structure_svg()


def _fig_signal(_book: Book) -> str:
    return signal_svg()


def _fig_strip(_book: Book) -> str:
    return strip_svg()


def _fig_keylights(_book: Book) -> str:
    return keylights_svg()


def _fig_folder(_book: Book) -> str:
    return folder_html()


FIGS: Final[dict[str, Callable[[Book], str]]] = {
    "keyboard": _fig_keyboard,
    "encoder": _fig_encoder,
    "structure": _fig_structure,
    "signal": _fig_signal,
    "strip": _fig_strip,
    "keylights": _fig_keylights,
    "folder": _fig_folder,
    "pagemap": pagemap_html,
}
FLOATS: Final[frozenset[str]] = frozenset({"folder"})


# --------------------------------------------------------------------------------------------
# The text
# --------------------------------------------------------------------------------------------
def slug(text: str) -> str:
    """Convert heading text into a URL-safe anchor slug."""
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


class Book:
    """Renders manual Markdown into HTML and tracks chapters, anchors, and references."""

    def __init__(self, dest_pages: dict[str, str]) -> None:
        self.dest_pages: dict[str, str] = dest_pages
        self.chapters: list[dict[str, str]] = []
        self.ids: set[str] = set()
        self.refs: set[str] = set()
        self.keys: set[str] = set()
        self.figs: int = 0

    def pageref(self, ident: str) -> str:
        """Record a cross-reference and return its page-number link HTML."""
        invariant(len(ident) > 0, "pageref ident must be non-empty")
        self.refs.add(ident)
        page_num = self.dest_pages.get(ident)
        return '<a class="pg" href="#%s">page %s</a>' % (ident, page_num if page_num else "00")

    def inline(self, text: str) -> str:
        """Render inline Markdown syntax, button badges, and page references."""
        rendered = esc(text)

        def replace_key(match: re.Match[str]) -> str:
            name = match.group(1)
            if name not in BUTTONS:
                die("manual.md: [[%s]] is no button of the S61" % name)
            self.keys.add(name)
            return "<kbd>%s</kbd>" % name

        def replace_ref(match: re.Match[str]) -> str:
            return self.pageref(match.group(1))

        rendered = re.sub(r"\[\[([^\]]+)\]\]", replace_key, rendered)
        rendered = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", rendered)
        rendered = re.sub(r"`([^`]+)`", r"<code>\1</code>", rendered)
        rendered = re.sub(r"\{p:([\w-]+)\}", replace_ref, rendered)
        return rendered

    def table(self, rows: Sequence[str], widths: Sequence[str] | None) -> str:
        """Render a Markdown pipe table to HTML."""
        invariant(len(rows) > 0, "table requires at least one row")
        cells = [
            [cell.strip() for cell in row.strip().strip("|").split("|")]
            for row in rows
            if not re.match(r"^\|[\s:|-]+\|$", row.strip())
        ]
        invariant(len(cells) > 0, "table must have a header row")
        head, body = cells[0], cells[1:]
        out = ['<table class="%s">' % ("keep" if len(body) <= 6 else "long")]
        if widths:
            cols = "".join('<col style="width:%s%%">' % w for w in widths)
            out.append("<colgroup>%s</colgroup>" % cols)
        head_cells = "".join("<th>%s</th>" % self.inline(c) for c in head)
        out.append("<thead><tr>%s</tr></thead><tbody>" % head_cells)
        for row in body:
            group = len(head) == 3 and head[0] == "Tab" and row[0] != ""
            row_cells = "".join("<td>%s</td>" % self.inline(c) for c in row)
            out.append("<tr%s>%s</tr>" % (' class="group"' if group else "", row_cells))
        out.append("</tbody></table>")
        return "".join(out)

    def _render_chapter(self, line: str, open_section: bool) -> tuple[list[str], bool]:
        """Render a '# id | Title | Summary' chapter header."""
        parts = [part.strip() for part in line[2:].split("|")]
        if len(parts) != 3:
            die("manual.md: a chapter needs '# id | Title | Summary': %s" % line)
        ident, title, summary = parts
        self.ids.add(ident)
        self.chapters.append({"id": ident, "title": title, "summary": summary})
        out: list[str] = []
        if open_section:
            out.append("</section>")
        strip = "".join('<i style="background:%s"></i>' % c for c in TRACKS)
        out.append(
            '<section class="chapter" id="%s"><header class="band">'
            '<div class="strip">%s</div><div class="in"><div class="no">%02d</div>'
            "<div><h1>%s</h1><p>%s</p></div></div></header>"
            % (ident, strip, len(self.chapters), self.inline(title), self.inline(summary))
        )
        return out, True

    def _render_heading(self, line: str) -> str:
        """Render a level-2 or level-3 heading with an explicit or slugged anchor id."""
        level = 2 if line.startswith("## ") else 3
        match = re.match(r"^#+ (.*?)(?:\s*\{#([\w-]+)\})?$", line)
        if match is None:
            raise InvariantError("invariant violation: heading line must match markdown heading")
        ident = match.group(2) or slug(match.group(1))
        if ident in self.ids:
            die("manual.md: two headings have the id %s" % ident)
        self.ids.add(ident)
        return '<h%d id="%s">%s</h%d>' % (level, ident, self.inline(match.group(1)), level)

    def _render_screen(self, lines: Sequence[str], index: int) -> tuple[str, int]:
        """Render an @screen directive and any following @c callout lines."""
        key, _, caption = lines[index].rstrip()[8:].partition("|")
        key = key.strip()
        marks: list[tuple[int, int, int]] = []
        notes: list[str] = []
        index += 1
        while index < len(lines) and lines[index].startswith("@c "):
            head, _, note = lines[index][3:].partition("|")
            n, x, y = [int(v) for v in head.split()]
            marks.append((n, x, y))
            notes.append("<li><i>%d</i>%s</li>" % (n, self.inline(note.strip())))
            index += 1
        self.figs += 1
        legend = '<ol class="legend">%s</ol>' % "".join(notes) if notes else ""
        figure = '<figure class="shot">%s<figcaption>%s</figcaption>%s</figure>' % (
            screens_html(key, marks),
            self.inline(caption.strip()),
            legend,
        )
        return figure, index

    def _render_fig(self, line: str) -> str:
        """Render an @fig generated diagram directive."""
        name, _, caption = line[5:].partition("|")
        name = name.strip()
        if name not in FIGS:
            die("manual.md: no drawing named %s" % name)
        cls_extra = " floatr" if name in FLOATS else ""
        return '<figure class="fig%s">%s<figcaption>%s</figcaption></figure>' % (
            cls_extra,
            FIGS[name](self),
            self.inline(caption.strip()),
        )

    def _render_box(self, line: str) -> str:
        """Render a '> TIP | ...' or '> NOTE | ...' callout box."""
        tag, _, body = line[2:].partition("|")
        tag = tag.strip()
        if tag not in ("TIP", "NOTE"):
            die("manual.md: a box starts with TIP or NOTE: %s" % line)
        return '<div class="box %s"><span class="tag">%s</span><p>%s</p></div>' % (
            tag.lower(),
            tag,
            self.inline(body.strip()),
        )

    def _render_list(self, lines: Sequence[str], index: int, *, ordered: bool) -> tuple[str, int]:
        """Render a bullet or numbered list block."""
        items: list[str] = []
        if ordered:
            while index < len(lines) and re.match(r"^\d+\. ", lines[index]):
                body = re.sub(r"^\d+\. ", "", lines[index]).strip()
                items.append("<li>%s</li>" % self.inline(body))
                index += 1
            return '<ol class="steps">%s</ol>' % "".join(items), index
        while index < len(lines) and lines[index].startswith("- "):
            items.append("<li>%s</li>" % self.inline(lines[index][2:].strip()))
            index += 1
        return "<ul>%s</ul>" % "".join(items), index

    def _render_paragraph(self, lines: Sequence[str], index: int) -> tuple[str, int]:
        """Render a contiguous paragraph block."""
        para: list[str] = []
        stop_re = r"^(#|@|\||> |- |\d+\. |\{cols:)"
        while index < len(lines) and lines[index].strip() and not re.match(stop_re, lines[index]):
            para.append(lines[index].strip())
            index += 1
        joined = " ".join(para)
        cls = ' class="lead"' if joined.endswith(":") else ""
        return "<p%s>%s</p>" % (cls, self.inline(joined)), index

    def render(self, text: str) -> str:
        """Render the full manual Markdown document into HTML sections."""
        lines = text.split("\n")
        out: list[str] = []
        index = 0
        widths: list[str] | None = None
        open_section = False
        while index < len(lines):
            line = lines[index].rstrip()
            if not line.strip():
                index += 1
            elif line.startswith("# "):
                chunk, open_section = self._render_chapter(line, open_section)
                out.extend(chunk)
                index += 1
            elif line.startswith("## ") or line.startswith("### "):
                out.append(self._render_heading(line))
                index += 1
            elif line.startswith("@screen "):
                figure, index = self._render_screen(lines, index)
                out.append(figure)
            elif line.startswith("@fig "):
                out.append(self._render_fig(line))
                index += 1
            elif line.strip() == "@cols":
                out.append('<div class="twocol">')
                index += 1
            elif line.strip() == "@endcols":
                out.append("</div>")
                index += 1
            elif line.strip() == "@break":
                out.append('<div class="pb"></div>')
                index += 1
            elif line.startswith("{cols:"):
                widths = line[6:].strip(" }").split()
                index += 1
            elif line.startswith("|"):
                rows: list[str] = []
                while index < len(lines) and lines[index].startswith("|"):
                    rows.append(lines[index])
                    index += 1
                out.append(self.table(rows, widths))
                widths = None
            elif line.startswith("> "):
                out.append(self._render_box(line))
                index += 1
            elif line.startswith("- "):
                block, index = self._render_list(lines, index, ordered=False)
                out.append(block)
            elif re.match(r"^\d+\. ", line):
                block, index = self._render_list(lines, index, ordered=True)
                out.append(block)
            else:
                block, index = self._render_paragraph(lines, index)
                out.append(block)
        if open_section:
            out.append("</section>")
        for pos in range(2, len(out)):  # heading, one paragraph, picture: stay on one page
            if (
                out[pos].startswith("<figure")
                and out[pos - 1].startswith("<p>")
                and out[pos - 2].startswith("<h2")
            ):
                out[pos - 1] = '<p class="lead">' + out[pos - 1][3:]
        return "\n".join(out)

    def toc_html(self) -> str:
        """Render the table-of-contents grid."""
        rows: list[str] = []
        for n, ch in enumerate(self.chapters, 1):
            rows.append(
                '<a href="#%s"><span class="n">%02d</span>'
                '<span class="t">%s</span><span class="s">%s</span>'
                '<span class="p">%s</span></a>'
                % (
                    ch["id"],
                    n,
                    esc(ch["title"]),
                    esc(ch["summary"]),
                    self.dest_pages.get(ch["id"], ""),
                )
            )
        return '<div class="toc">%s</div>' % "".join(rows)


def cover_html() -> str:
    """Render the manual cover page HTML."""
    strip = "".join('<i style="background:%s"></i>' % c for c in TRACKS)
    return (
        '<div class="cover"><div class="strip">%s</div><div class="kicker">USER MANUAL</div>'
        "<h1>S61 <span>and</span> S49 MK2 <span>for</span> MPC</h1>"
        '<div class="lead">Run a standalone MPC from the keyboard: both color screens, '
        "every knob and button, the 4-D encoder, the touch strip, and the key lights.</div>"
        '<div class="shots">%s%s</div><div class="by"><span>%s</span><span>%s</span></div>'
        '<div class="kb">%s</div></div>'
    ) % (
        strip,
        screens_html("clips"),
        screens_html("mixer"),
        AUTHOR.upper(),
        DATE.upper(),
        cover_keys_svg(),
    )


def cover_keys_svg() -> str:
    """The lower edge of the cover: the keys with their lights in the eight track colors."""
    lights: dict[int, tuple[str, str]] = {}
    for k in range(61):
        lights[k] = (TRACKS[(k * 8) // 61], "bar")
    body = R(0, 0, 210, 4.2, "#0b0c0f", rx=0) + keys_svg(0, 6.4, 210, 44, 36, lights, 2.1)
    return svg(210, 50, body)


# --------------------------------------------------------------------------------------------
# Checks
# --------------------------------------------------------------------------------------------
PASSIVE_OK: Final[frozenset[str]] = frozenset({"open"})
IRREGULAR: Final[frozenset[str]] = frozenset(
    {
        "sent",
        "found",
        "heard",
        "brought",
        "chosen",
        "driven",
        "written",
        "drawn",
        "hidden",
        "lost",
        "led",
        "run",
        "fed",
        "made",
        "done",
        "given",
        "taken",
        "shown",
        "seen",
        "known",
        "built",
        "held",
        "kept",
        "left",
        "put",
        "set",
        "cut",
        "laid",
        "spread",
        "shut",
        "lit",
        "read",
        "told",
        "sung",
        "said",
        "meant",
        "worn",
    }
)
BANNED: Final[tuple[str, ...]] = (
    r"\bC:[/\\]",
    r"\b(?:AI|LLM|language model|Claude|ChatGPT)\b",
    r"\b\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}\b",
)


def style_check(blocks: Sequence[str]) -> None:
    """Check prose blocks for passive voice, contrast turns, questions, and banned patterns."""
    irregular_alt = "|".join(sorted(IRREGULAR))
    passive_re = re.compile(
        r"\b(is|are|was|were|be|been|being|gets|get|got|getting)\s+"
        r"(?:\w+ly\s+|not\s+|also\s+|still\s+)?(\w+)\b",
        re.I,
    )
    by_re = re.compile(r"\b(\w+ed|%s)\s+by\b" % irregular_alt, re.I)
    contrast_re = re.compile(
        r"\brather than\b|\binstead\b|\bmore than just\b|\bwhether you\b|\bso that you can\b",
        re.I,
    )
    for block in blocks:
        plain = re.sub(r"\s+", " ", block).strip()
        plain = re.sub(r"^(\d+\.|-) ", "", plain)
        sentences = [s for s in re.split(r"(?<=[.!?])\s+", plain) if s]
        if len(sentences) > 3 and not block.startswith("|"):
            warn("style: more than three sentences in: %s" % plain[:90])
        for sentence in sentences:
            for match in passive_re.finditer(sentence):
                word = match.group(2).lower()
                if (word.endswith("ed") or word in IRREGULAR) and word not in PASSIVE_OK:
                    warn("style passive? '%s' in: %s" % (match.group(0), sentence[:120]))
            for match in by_re.finditer(sentence):
                warn("style passive? '%s' in: %s" % (match.group(0), sentence[:120]))
            if re.search(r"\bnot\b[^.;:]{0,60}?,?\s+but\b", sentence, re.I) or contrast_re.search(
                sentence
            ):
                warn("style contrast? in: %s" % sentence[:120])
            if "?" in sentence and "{" not in sentence:
                warn("style question? in: %s" % sentence[:120])
            for pattern in BANNED:
                if re.search(pattern, sentence):
                    die("manual.md must not print this: %s" % sentence[:120])


def c_setup_options() -> list[tuple[str | None, list[str]]]:
    """The tabs and option names defined in helper/app/app_options.c."""
    src = read(os.path.join(PROJECT, "helper", "app", "app_options.c"))
    specs_match = re.search(r"APP_OPTION_SPECS\[[^\]]+\]\s*=\s*\{(.*?)\n\};", src, re.S)
    if not specs_match:
        die("helper/app/app_options.c: APP_OPTION_SPECS not found")
    specs = dict(
        re.findall(r'\[(APP_OPTION_[A-Z0-9_]+)\]\s*=\s*\{\s*"([^"]+)"', specs_match.group(1))
    )
    if not specs:
        die("helper/app/app_options.c: no option specs parsed")

    tabs_match = re.search(r"APP_SETUP_TABS\[[^\]]+\]\s*=\s*\{(.*?)\n\};", src, re.S)
    if not tabs_match:
        die("helper/app/app_options.c: APP_SETUP_TABS not found")
    tabs = re.findall(
        r'\{\s*"([^"]+)"\s*,\s*\d+u?\s*,\s*\{([^}]*)\}\s*\}',
        tabs_match.group(1),
        re.S,
    )
    if not tabs:
        die("helper/app/app_options.c: no setup tabs parsed")

    out: list[tuple[str | None, list[str]]] = []
    for title, option_block in tabs:
        out.append((None, [title]))
        seen: set[str] = set()
        for symbol in re.findall(r"\bAPP_OPTION_[A-Z0-9_]+\b", option_block):
            if symbol == "APP_OPTION_INDEX_NONE":
                continue
            if symbol not in specs:
                die("helper/app/app_options.c: unknown option symbol %s" % symbol)
            if symbol not in seen:
                seen.add(symbol)
                out.append((specs[symbol], []))
    return out


def checks(text: str, book: Book) -> None:
    """Validate manual completeness, references, buttons, images, and prose style."""
    errors: list[str] = []
    plain = re.sub(r"[*`]|\[\[|\]\]", "", text)
    # A bold lead-in is a label, not a sentence.
    unled = re.sub(r"(?m)(^|\| |^\d+\. |^- |^@c [\d ]+\| )\*\*[^*]{1,40}\.\*\* ", r"\1", text)
    unled = re.sub(r"[*`]|\[\[|\]\]", "", unled)
    for name, choices in c_setup_options():
        if name is None:
            if "**%s**" % choices[0] not in text:
                errors.append("manual.md has no row for the Setup tab '%s'" % choices[0])
            continue
        row = [
            line
            for line in plain.split("\n")
            if line.startswith("|") and line.count("|") == 4 and line.split("|")[2].strip() == name
        ]
        if not row:
            errors.append("manual.md has no row for the Setup option '%s'" % name)
            continue
        for choice in choices:
            if choice.lower() not in row[0].lower():
                errors.append("the Setup option '%s' lacks the choice '%s'" % (name, choice))
    for ref in book.refs:
        if ref not in book.ids:
            errors.append("{p:%s} points nowhere" % ref)
    for button in BUTTONS:
        if button not in book.keys:
            errors.append("the manual never shows the button [[%s]]" % button)
    for filename in sorted(os.listdir(IMG)):
        if filename.startswith("scr-") and filename[4:-4] not in USED:
            warn("manual/img/%s is not in the manual" % filename)
    if "independent project" not in plain or "MIT" not in plain:
        errors.append(
            "the credits must name the MIT license and say that this is an independent project"
        )
    if errors:
        die(errors)
    blocks: list[str] = []
    for para in re.split(r"\n\s*\n", unled):
        for line in para.split("\n"):
            if line.startswith("|"):
                blocks += [
                    cell for cell in line.strip("|").split("|") if not re.match(r"^[\s:-]*$", cell)
                ]
            elif re.match(r"^(@c |@screen |@fig |> |- |\d+\. |#)", line):
                blocks.append(line.split("|", 1)[-1] if line[0] in "@>#" else line)
        rest = " ".join(
            line
            for line in para.split("\n")
            if not re.match(r"^(\||@|> |- |\d+\. |#|\{cols)", line)
        )
        if rest.strip():
            blocks.append(rest)
    style_check(blocks)


# --------------------------------------------------------------------------------------------
# PDF (Chrome, Edge or Chromium, headless)
# --------------------------------------------------------------------------------------------
def find_browser(explicit: str | None) -> str:
    """Locate a Chrome, Edge, or Chromium executable for headless PDF printing."""
    cands: list[str] = [c for c in (explicit, os.environ.get("S61_MANUAL_BROWSER")) if c]
    if sys.platform == "win32":
        for env_key in ("ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"):
            base = os.environ.get(env_key)
            if base:
                cands.append(os.path.join(base, "Google", "Chrome", "Application", "chrome.exe"))
                cands.append(os.path.join(base, "Microsoft", "Edge", "Application", "msedge.exe"))
    elif sys.platform == "darwin":
        cands += [
            "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
            "/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge",
            "/Applications/Chromium.app/Contents/MacOS/Chromium",
        ]
    browser_names = (
        "chrome",
        "google-chrome",
        "google-chrome-stable",
        "chromium",
        "chromium-browser",
        "msedge",
        "microsoft-edge",
    )
    for name in browser_names:
        found = shutil.which(name)
        if found:
            cands.append(found)
    for cand in cands:
        cleaned = cand.strip('"')
        if cleaned and os.path.isfile(cleaned):
            return cleaned
    die(
        "no Chrome, Edge or Chromium found. Name one with --browser PATH; "
        "--html-only skips the PDF."
    )


def print_pdf(browser: str, html_path: str, pdf_path: str) -> bytes:
    """Print html_path to pdf_path via a headless browser and return the PDF bytes."""
    invariant(len(browser) > 0, "browser path must be non-empty")
    invariant(os.path.isfile(html_path), "html_path must exist")
    profile = tempfile.mkdtemp(prefix="s61-manual-browser-")
    tmp_pdf = pdf_path + ".tmp"
    url = "file:///" + html_path.replace(os.sep, "/").lstrip("/").replace(" ", "%20")
    try:
        last = ""
        for headless in ("--headless=new", "--headless"):
            if os.path.exists(tmp_pdf):
                os.remove(tmp_pdf)
            cmd = [
                browser,
                headless,
                "--disable-gpu",
                "--no-first-run",
                "--disable-extensions",
                "--no-pdf-header-footer",
                "--generate-pdf-document-outline",
                "--user-data-dir=" + profile,
                "--print-to-pdf=" + tmp_pdf,
                url,
            ]
            try:
                proc = subprocess.run(
                    cmd,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    stdin=subprocess.DEVNULL,
                    timeout=PDF_TIMEOUT_SECONDS,
                )
                last = proc.stdout.decode("utf-8", "replace")[-600:]
            except subprocess.TimeoutExpired:
                last = "timed out after %d s" % PDF_TIMEOUT_SECONDS
            if os.path.isfile(tmp_pdf) and os.path.getsize(tmp_pdf) > PDF_MIN_BYTES:
                with open(tmp_pdf, "rb") as handle:
                    data = handle.read()
                if data[:5] == b"%PDF-":
                    try:
                        os.replace(tmp_pdf, pdf_path)
                    except OSError as exc:
                        die("cannot write %s (%s). Is the PDF open in a viewer?" % (pdf_path, exc))
                    return data
        die("the browser made no PDF (%s). Its last words: %s" % (browser, last.strip() or "none"))
    finally:
        shutil.rmtree(profile, ignore_errors=True)
        if os.path.exists(tmp_pdf):
            with contextlib.suppress(OSError):
                os.remove(tmp_pdf)


def pdf_pages_of_dests(data: bytes) -> tuple[dict[str, int], int]:
    """The page of every named destination from the PDF: {id: page}, and the page count."""
    try:
        objs = {
            int(match.group(1)): match.group(2)
            for match in re.finditer(rb"(\d+) 0 obj\s*(<<.*?>>)\s*(?:stream|endobj)", data, re.S)
        }
        cat = next(body for body in objs.values() if re.search(rb"/Type\s*/Catalog", body))
        pages_match = re.search(rb"/Pages (\d+) 0 R", cat)
        if pages_match is None:
            return {}, 0
        root = int(pages_match.group(1))
        order: list[int] = []
        stack: list[int] = [root]
        visited = 0
        while stack:
            visited += 1
            if visited > PDF_NODES_MAX:
                return {}, 0
            node = stack.pop()
            body = objs[node]
            if re.search(rb"/Type\s*/Pages", body):
                kids_match = re.search(rb"/Kids\s*\[(.*?)\]", body, re.S)
                if kids_match is None:
                    return {}, 0
                kids = [int(kid) for kid in re.findall(rb"(\d+) 0 R", kids_match.group(1))]
                stack.extend(reversed(kids))
            else:
                order.append(node)

        dests: dict[str, int] = {}
        dests_match = re.search(rb"/Dests (\d+) 0 R", cat)
        if dests_match is not None:
            dest_obj = objs[int(dests_match.group(1))]
            for name, page in re.findall(rb"/([^\s/\[\]<>]+)\s*\[\s*(\d+) 0 R", dest_obj):
                page_id = int(page)
                if page_id in order:
                    dests[name.decode("latin-1")] = order.index(page_id) + 1
        return dests, len(order)
    except (AttributeError, IndexError, KeyError, ValueError):
        return {}, 0


# --------------------------------------------------------------------------------------------
def build_html(css: str, dest_pages: dict[str, str]) -> tuple[str, Book, str]:
    """Build the complete standalone manual HTML document."""
    text = re.sub(r"<!--.*?-->", "", read(os.path.join(MANUAL, "manual.md")), flags=re.S)
    book = Book(dest_pages)
    body = book.render(text)
    strip = "".join('<i style="background:%s"></i>' % c for c in TRACKS)
    contents = (
        '<section class="contents"><header class="band"><div class="strip">%s</div>'
        '<div class="in"><div class="no">00</div><div><h1>Contents</h1>'
        "<p>The chapters follow the way a song grows. Every entry is a link.</p>"
        "</div></div></header>%s</section>"
    ) % (strip, book.toc_html())
    page = (
        '<!doctype html>\n<html lang="en"><head><meta charset="utf-8"><title>%s</title>\n'
        '<meta name="author" content="%s">\n'
        "<!-- Written by tools/make_manual.py. Do not edit: change manual/manual.md "
        "or manual/manual.css and run it again. -->\n"
        "<style>\n%s\n</style></head><body>\n%s\n%s\n%s\n</body></html>\n"
    ) % (esc(TITLE), esc(AUTHOR), css, cover_html(), contents, body)
    return page, book, text


def main() -> None:
    """Entry point for building the HTML and optional PDF user manual."""
    parser = argparse.ArgumentParser(description="Build the S61 MK2 for MPC user manual.")
    parser.add_argument("--html-only", action="store_true")
    parser.add_argument("--browser")
    args = parser.parse_args()
    fonts = os.path.join(MANUAL, "fonts")
    tokens = {
        "font_regular": b64(os.path.join(fonts, "TitilliumWeb-Regular.ttf")),
        "font_semibold": b64(os.path.join(fonts, "TitilliumWeb-SemiBold.ttf")),
        "font_bold": b64(os.path.join(fonts, "TitilliumWeb-Bold.ttf")),
        "strip": ", ".join(
            "%s %g%% %g%%" % (c, i * 12.5, (i + 1) * 12.5) for i, c in enumerate(TRACKS)
        ),
    }

    def replace_token(match: re.Match[str]) -> str:
        return tokens[match.group(1)]

    css = re.sub(r"\{\{(\w+)\}\}", replace_token, read(os.path.join(MANUAL, "manual.css")))
    page, book, text = build_html(css, {})
    checks(text, book)
    with open(OUT_HTML, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(page)
    print("make_manual: wrote %s" % os.path.relpath(OUT_HTML, PROJECT))
    if not args.html_only:
        browser = find_browser(args.browser)
        data = print_pdf(browser, OUT_HTML, OUT_PDF)
        pages = 0
        for _ in range(PDF_PASSES_MAX):  # page numbers settle in a pass or two
            dests, pages = pdf_pages_of_dests(data)
            wanted = [ch["id"] for ch in book.chapters] + sorted(book.refs)
            if not all(w in dests for w in wanted):
                missing = ", ".join(w for w in wanted if w not in dests)
                warn("could not read every page number back from the PDF: %s" % missing)
            known = {k: str(v) for k, v in dests.items()}
            if known == {k: str(v) for k, v in book.dest_pages.items()}:
                break
            page, book, text = build_html(css, known)
            with open(OUT_HTML, "w", encoding="utf-8", newline="\n") as handle:
                handle.write(page)
            data = print_pdf(browser, OUT_HTML, OUT_PDF)
        else:
            warn("the page numbers still moved after three passes: run again")
        pdf_mb = os.path.getsize(OUT_PDF) / 1048576.0
        rel_pdf = os.path.relpath(OUT_PDF, PROJECT)
        print("make_manual: wrote %s (%d pages, %.1f MB)" % (rel_pdf, pages, pdf_mb))
    print("make_manual: %d chapters, %d pictures of the screens" % (len(book.chapters), len(USED)))
    if WARNINGS:
        print("make_manual: %d warning(s), listed above." % len(WARNINGS))


if __name__ == "__main__":
    main()

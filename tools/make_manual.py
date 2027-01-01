#!/usr/bin/env python3
"""Builds the S61 MK2 for MPC user manual: manual/S61-MK2-for-MPC-Manual.html and .pdf.

    python tools/make_manual.py [--html-only] [--browser PATH]

Needs Pillow, and Chrome, Edge or Chromium for the PDF. Everything else is in the repository:

    manual/manual.md     the text
    manual/manual.css    the look
    manual/img/scr-*.png the pages of the S61's two screens, 960 x 272 pixels, as the helper draws them
    manual/fonts/        Titillium Web (SIL Open Font License), the font of the screens

The text is Markdown with a few additions:

    # id | Title | Summary      a chapter
    ## Heading {#id}            a heading that {p:id} can point to
    [[Rec]]                     a button of the S61
    {p:id}                      "page N" of a chapter or heading
    @screen key | caption       the picture manual/img/scr-key.png. Lines that follow it and start with
    @c 1 120 40 | text          put a numbered mark at pixel 120, 40 of the picture and the text under it
    @fig name | caption         a drawing made by this script
    @cols ... @endcols          two columns
    @break                      a new page
    {cols: 30 70}               the column widths of the next table, in percent
    > TIP | text                a box. NOTE works the same way

The script stops when the text names a picture, a drawing, a page or a button that does not exist, or when it
misses a Setup option of helper/app/app_options.c. It warns about sentences that look passive, about
"not X but Y" turns and about paragraphs of more than three sentences.
"""
import argparse
import base64
import html
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
MANUAL = os.path.join(PROJECT, "manual")
IMG = os.path.join(MANUAL, "img")
OUT_HTML = os.path.join(MANUAL, "S61-MK2-for-MPC-Manual.html")
OUT_PDF = os.path.join(MANUAL, "S61-MK2-for-MPC-Manual.pdf")
TITLE = "S61 and S49 MK2 for MPC User Manual"
AUTHOR = "anthonytheinventor"
DATE = "December 29, 2026"

TRACKS = ["#ff0000", "#ffd700", "#00ff80", "#00aaff", "#6040ff", "#ff00c0", "#ff8000", "#a0ff20"]      # the song's eight tracks
LAV, DARK, RED, GREEN, YELLOW = "#c6cbe8", "#14161c", "#e3234a", "#1fdd77", "#ffd21e"
PANEL, PANEL2, LINE, LINE2, TEXT, SOFT, QUIET = "#171a20", "#1f232b", "#2c313b", "#3b414d", "#dfe3ea", "#a9b0bd", "#7d8594"
BUTTONS = ["Shift", "Scale", "Arp", "Undo", "Quantize", "Auto", "Loop", "Metro", "Tempo", "Play", "Rec", "Stop", "M", "S", "Preset", "Page",
           "Scene", "Pattern", "Track", "Key Mode", "Clear", "Browser", "Plug-in", "Mixer", "Instance", "MIDI", "Setup", "Fixed Vel"] + \
          ["F%d" % i for i in range(1, 9)]

WARNINGS = []


def warn(msg):
    WARNINGS.append(msg)
    print("make_manual: warning: " + msg)


def die(msgs):
    for m in ([msgs] if isinstance(msgs, str) else msgs):
        print("make_manual: error: " + m, file=sys.stderr)
    sys.exit(1)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def esc(s):
    return html.escape(s, quote=True)


def b64(path):
    with open(path, "rb") as f:
        return base64.b64encode(f.read()).decode("ascii")


# --------------------------------------------------------------------------------------------
# Pictures of the screens
# --------------------------------------------------------------------------------------------
_halves = {}
USED = set()


def screen_halves(key, scale=2):
    """The left and the right screen of manual/img/scr-key.png as data URIs, enlarged pixel for pixel."""
    if (key, scale) not in _halves:
        from PIL import Image
        path = os.path.join(IMG, "scr-%s.png" % key)
        if not os.path.isfile(path):
            die("manual.md: no picture manual/img/scr-%s.png" % key)
        im = Image.open(path).convert("RGB")
        if im.size != (960, 272):
            die("scr-%s.png is %d x %d, not 960 x 272" % ((key,) + im.size))
        out = []
        for x in (0, 480):
            half = im.crop((x, 0, x + 480, 272))
            if scale != 1:
                half = half.resize((480 * scale, 272 * scale), Image.Resampling.NEAREST)
            buf = io.BytesIO()
            half.save(buf, "PNG", optimize=True)
            out.append("data:image/png;base64," + base64.b64encode(buf.getvalue()).decode("ascii"))
        _halves[(key, scale)] = out
    USED.add(key)
    return _halves[(key, scale)]


def screens_html(key, marks=()):
    left, right = screen_halves(key)
    sides = ["", ""]
    for n, x, y in marks:
        side = 0 if x <= 480 else 1
        sides[side] += '<span class="mk" style="left:%.2f%%;top:%.2f%%">%d</span>' % ((x - 480 * side) / 4.8, y / 2.72, n)
    return ('<div class="screens"><div class="scr"><img src="%s" alt="">%s</div><div class="scr"><img src="%s" alt="">%s</div></div>'
            % (left, sides[0], right, sides[1]))


# --------------------------------------------------------------------------------------------
# Drawings
# --------------------------------------------------------------------------------------------
def T(x, y, s, size=2.6, fill=TEXT, anchor="start", weight=400, track=0.0, extra=""):
    return ('<text x="%.2f" y="%.2f" font-family="Titillium Web, sans-serif" font-size="%.2f" font-weight="%d" fill="%s" text-anchor="%s" letter-spacing="%.2f"%s>%s</text>'
            % (x, y, size, weight, fill, anchor, track, extra, esc(s)))


def R(x, y, w, h, fill="none", stroke="none", sw=0.2, rx=0.6, extra=""):
    return '<rect x="%.2f" y="%.2f" width="%.2f" height="%.2f" rx="%.2f" fill="%s" stroke="%s" stroke-width="%.2f"%s/>' % (x, y, w, h, rx, fill, stroke, sw, extra)


def mark(x, y, n, r=2.3):
    return ('<circle cx="%.2f" cy="%.2f" r="%.2f" fill="%s" stroke="#000" stroke-width=".35"/>' % (x, y, r, LAV)
            + T(x, y + r * 0.42, str(n), r * 1.25, DARK, "middle", 700))


def arrow(x1, y1, x2, y2, color=SOFT, w=0.35):
    import math
    a = math.atan2(y2 - y1, x2 - x1)
    h = 1.5
    p = [(x2, y2), (x2 - h * math.cos(a - 0.45), y2 - h * math.sin(a - 0.45)), (x2 - h * math.cos(a + 0.45), y2 - h * math.sin(a + 0.45))]
    return ('<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="%s" stroke-width="%.2f"/>' % (x1, y1, x2 - h * 0.7 * math.cos(a), y2 - h * 0.7 * math.sin(a), color, w)
            + '<polygon points="%s" fill="%s"/>' % (" ".join("%.2f,%.2f" % q for q in p), color))


def keycap(x, y, s, size=2.3, anchor="start"):
    w = len(s) * size * 0.62 + 2.2
    x0 = x - (w if anchor == "end" else w / 2 if anchor == "middle" else 0)
    return R(x0, y - size * 1.05, w, size * 1.55, LAV, rx=0.5) + T(x0 + w / 2, y, s.upper(), size, DARK, "middle", 600, 0.08)


def svg(w, h, body, cls=""):
    return '<svg viewBox="0 0 %g %g" xmlns="http://www.w3.org/2000/svg"%s>%s</svg>' % (w, h, cls and ' class="%s"' % cls, body)


def keys_svg(x0, y0, w, h, whites, lights=None, ly=None):
    """A row of piano keys starting on C, with the light of each key above it. lights: {key index: (color, shape)}."""
    o = []
    ww = w / whites
    o.append(R(x0, y0, w, h, "#e9ebf0", rx=0.4))
    for i in range(1, whites):
        o.append('<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" stroke="#8a8f99" stroke-width=".18"/>' % (x0 + i * ww, y0, x0 + i * ww, y0 + h))
    pos = {}                                               # chromatic index -> center x
    n = 0
    for i in range(whites):
        pos[n] = x0 + (i + 0.5) * ww
        n += 1
        if i % 7 in (0, 1, 3, 4, 5) and i < whites - 1:
            bx = x0 + (i + 1) * ww
            o.append(R(bx - ww * 0.29, y0, ww * 0.58, h * 0.6, "#101114", rx=0.25))
            pos[n] = bx
            n += 1
    for k, (color, shape) in (lights or {}).items():
        if k in pos:
            x, y = pos[k], (y0 - 1.7 if ly is None else ly)
            if shape == "diamond":
                o.append('<path d="M%.2f %.2f l1.1 1.1 l-1.1 1.1 l-1.1 -1.1z" fill="%s"/>' % (x, y - 1.1, color))
            elif shape == "ring":
                o.append('<circle cx="%.2f" cy="%.2f" r=".8" fill="none" stroke="%s" stroke-width=".4"/>' % (x, y, color))
            elif shape == "bar":
                o.append(R(x - ww * 0.36, y - 0.45, ww * 0.72, 0.9, color, rx=0.2))
            else:
                o.append('<circle cx="%.2f" cy="%.2f" r=".95" fill="%s"/>' % (x, y, color))
    return "".join(o)


def keyboard_svg(numbers=True):
    """The S61 MK2 from above: a plan of the controls, drawn for this manual."""
    W, H = 178.0, 104.0
    o = [R(0, 0, W, H, "#111317", LINE2, 0.3, 2.4), R(3, 3, W - 6, 53, "#16181d", "none", 0, 1.6)]

    def btn(x, y, w, s, h=5.4, size=2.0):
        return R(x, y, w, h, "#262a33", LINE2, 0.18, 0.7) + T(x + w / 2, y + h / 2 + size * 0.36, s, size, "#e3e6ec", "middle", 600, 0.03)

    def tri(x, y, dx, dy):
        return '<polygon points="%.2f,%.2f %.2f,%.2f %.2f,%.2f" fill="#e3e6ec"/>' % (
            x + dx * 1.0, y + dy * 1.0, x - dx * 0.8 + dy * 1.0, y - dy * 0.8 + dx * 1.0, x - dx * 0.8 - dy * 1.0, y - dy * 0.8 - dx * 1.0)

    # 1 and 2: edit buttons and transport
    for r, row in enumerate((("SHIFT", "SCALE", "ARP"), ("UNDO", "QUANTIZE", "AUTO"), ("LOOP", "METRO", "TEMPO"), ("PLAY", "REC", "STOP"))):
        for c, s in enumerate(row):
            o.append(btn(6 + c * 12.2, (8, 14.4, 27, 33.4)[r], 11.6, s))
    # 3 and 4: mute, solo, presets, pages
    o.append(btn(44.6, 8, 5.5, "M") + btn(50.7, 8, 5.5, "S"))
    o.append(btn(44.6, 16, 11.6, "PRESET\u00a0\u00a0\u00a0\u00a0\u00a0") + tri(54, 18.7, 0, -1) + btn(44.6, 22.2, 11.6, "PRESET\u00a0\u00a0\u00a0\u00a0\u00a0") + tri(54, 24.9, 0, 1))
    o.append(T(50.4, 31.9, "PAGE", 1.8, SOFT, "middle", 600, 0.1))
    o.append(btn(44.6, 33.4, 5.5, "") + tri(47.35, 36.1, -1, 0) + btn(50.7, 33.4, 5.5, "") + tri(53.45, 36.1, 1, 0))
    # 5: the mode buttons
    for r, s in enumerate(("SCENE", "PATTERN", "TRACK", "KEY MODE", "CLEAR")):
        o.append(btn(58.6, 8 + r * 6.35, 12.6, s))
    # 6, 7, 8: F1-F8, the screens, the knobs
    cx, cw = 74.4, 59.0
    sw = (cw - 1.6) / 2
    sh = sw * 272 / 480
    o.append(R(cx - 1, 14.2, cw + 2, sh + 2, "#000", rx=0.8))
    left, right = screen_halves("clips", 1)
    o.append('<image href="%s" x="%.2f" y="15.2" width="%.2f" height="%.2f"/>' % (left, cx, sw, sh))
    o.append('<image href="%s" x="%.2f" y="15.2" width="%.2f" height="%.2f"/>' % (right, cx + sw + 1.6, sw, sh))
    for i in range(8):
        x = cx + (i // 4) * (sw + 1.6) + (i % 4 + 0.5) * sw / 4
        o.append(R(x - 3.2, 8, 6.4, 3.8, "#262a33", LINE2, 0.18, 0.6) + T(x, 10.7, "F%d" % (i + 1), 2.0, "#e3e6ec", "middle", 600))
        o.append('<circle cx="%.2f" cy="45" r="3.1" fill="#262a33" stroke="%s" stroke-width=".2"/><circle cx="%.2f" cy="45" r="2.1" fill="#343944"/>' % (x, LINE2, x))
        o.append('<line x1="%.2f" y1="43" x2="%.2f" y2="44.3" stroke="#e3e6ec" stroke-width=".35"/>' % (x, x))
    # 9 and 10: the right block and the encoder
    for r, row in enumerate((("BROWSER", "PLUG-IN", "MIXER"), ("INSTANCE", "MIDI", "SETUP"))):
        for c, s in enumerate(row):
            o.append(btn(136.2 + c * 12.4, 8 + r * 6.4, 11.8, s))
    ex, ey = 154.5, 38
    o.append('<circle cx="%.2f" cy="%.2f" r="8.6" fill="#262a33" stroke="%s" stroke-width=".25"/><circle cx="%.2f" cy="%.2f" r="6" fill="#343944" stroke="%s" stroke-width=".2"/>' % (ex, ey, LINE2, ex, ey, LINE2))
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        o.append(R(ex + dx * 7.3 - 0.65, ey + dy * 7.3 - 0.65, 1.3, 1.3, "#fff", rx=0.3))
    # 11, 12, 13: left of the keys
    for c, s in enumerate(("FIXED VEL", "OCTAVE -", "OCTAVE +")):
        o.append(btn(6 + c * 12.2, 59.5, 11.6, s, 4.6, 1.8))
    for x in (9.5, 24):
        o.append(R(x, 67.5, 8, 21, "#0b0c0f", LINE2, 0.2, 1.2) + R(x + 1.3, 73.5, 5.4, 9, "#2b3039", rx=0.8))
    o.append(R(6, 92.5, 35.8, 4.6, "#0b0c0f", LINE2, 0.2, 1))
    for i in range(14):
        o.append('<circle cx="%.2f" cy="94.8" r=".45" fill="%s"/>' % (8.6 + i * 2.35, "#fff" if i < 6 else "#4a505c"))
    # 14: the keys and their lights, in C minor with a chord held
    lights = {}
    for k in range(61):
        if k % 12 == 0:
            lights[k] = (RED, "bar")
        elif k in (27, 31, 34):
            lights[k] = (GREEN, "bar")
        elif k % 12 in (2, 3, 5, 7, 8, 10):
            lights[k] = (YELLOW, "bar")
    o.append(R(46, 59.4, 129, 2.6, "#0b0c0f", rx=0.3))
    o.append(keys_svg(46, 64, 129, H - 64, 36, lights, 60.7))
    if numbers:
        for n, x, y in ((1, 3.2, 11), (2, 3.2, 30), (3, 50.4, 5.2), (4, 42, 26), (5, 64.9, 5.2), (6, 103.9, 5), (7, 103.9, 30.5), (8, 103.9, 51),
                        (9, 154.6, 5.2), (10, 166.6, 38), (11, 43.6, 57.6), (12, 5, 78), (13, 44.4, 94.8), (14, 110.5, 80)):
            o.append(mark(x, y, n))
    return svg(W, H, "".join(o))


def encoder_svg():
    W, H = 178.0, 50.0
    o = []
    for i, (title, sub, color, lines) in enumerate((
            ("WHITE LIGHTS", "The encoder works the page on the keyboard.", "#ffffff",
             (("TURN", "Move the white frame, or change the framed field"), ("PUSH", "Open, pick, or confirm"), ("TILT", "Go where a light is bright. A dim light leads nowhere"))),
            ("RED LIGHTS", "The encoder works the MPC.", RED,
             (("TURN", "The MPC's data wheel"), ("PUSH", "The push of the data wheel"), ("TILT", "The MPC's cursor keys"))))):
        x0 = i * 90.5
        o.append(R(x0, 0, 87.5, H, PANEL, rx=1.4) + R(x0, 0, 87.5, 1.1, color, rx=0))
        o.append(T(x0 + 5, 8.6, title, 3.6, "#fff", weight=700, track=0.3) + T(x0 + 5, 13.6, sub, 3.0, SOFT))
        ex, ey = x0 + 17, 32
        o.append('<circle cx="%.2f" cy="%.2f" r="10.5" fill="#262a33" stroke="%s" stroke-width=".3"/><circle cx="%.2f" cy="%.2f" r="7.2" fill="#343944" stroke="%s" stroke-width=".25"/>' % (ex, ey, LINE2, ex, ey, LINE2))
        for j, (dx, dy) in enumerate(((0, -1), (1, 0), (0, 1), (-1, 0))):
            px, py = ex + dx * 8.85, ey + dy * 8.85
            if i == 0:
                bright = j != 3
                o.append(R(px - 1, py - 1, 2, 2, "#fff" if bright else "none", "#fff" if bright else "#8a8f99", 0.3, 0.4))
            else:
                o.append('<path d="M%.2f %.2f l1.35 1.35 l-1.35 1.35 l-1.35 -1.35z" fill="%s"/>' % (px, py - 1.35, RED))
        if i == 0:
            o.append(R(ex - 4.2, ey - 2.2, 8.4, 4.4, "none", "#fff", 0.4, 0.6) + T(ex, ey + 0.8, "FRAME", 2.0, "#fff", "middle", 600, 0.1))
        else:
            o.append(T(ex, ey + 0.9, "MPC", 2.3, "#fff", "middle", 600, 0.1))
        for j, (k, v) in enumerate(lines):
            y = 23.4 + j * 8.2
            o.append(T(x0 + 32, y, k, 2.5, SOFT, weight=600, track=0.25))
            words, line, rows = v.split(" "), "", []
            for wd in words:
                if len(line) + len(wd) > 31:
                    rows.append(line.strip())
                    line = ""
                line += wd + " "
            rows.append(line.strip())
            for r, text in enumerate(rows):
                o.append(T(x0 + 42, y + r * 3.7, text, 3.0, TEXT))
    return svg(W, H, "".join(o))


def structure_svg():
    W, H = 178.0, 70.0
    o = []
    names = ["Intro", "Verse", "Chorus", "Break", "Outro"]
    # clips
    o.append(R(0, 0, 52, H, PANEL, rx=1.4) + T(4, 8, "CLIPS", 3.6, "#fff", weight=700, track=0.3) + keycap(48, 7.7, "Shift + Scene", 2.3, "end"))
    o.append(T(4, 13.6, "Loops in rows", 3.0, SOFT))
    for r in range(5):
        for c in range(5):
            if (r * 3 + c) % 7 == 5:
                continue
            o.append(R(4 + c * 6.4, 19 + r * 6.4, 5.8, 5.2, TRACKS[c], rx=0.5, extra=' opacity="%s"' % ("1" if r == 1 else ".45")))
        o.append(T(38, 22.9 + r * 6.4, names[r], 2.9, "#fff" if r == 1 else SOFT, weight=600 if r == 1 else 400))
    o.append(R(3.2, 24.7, 45.6, 6.6, "none", "#fff", 0.4, 0.8))
    o.append(T(4, 57.5, "F1–F8 launch the clips", 3.0, TEXT) + T(4, 62, "of the outlined row.", 3.0, TEXT))
    # sequences with the arrangement
    x0 = 56
    o.append(R(x0, 0, 66, H, PANEL, rx=1.4) + T(x0 + 4, 8, "SEQUENCES", 3.6, "#fff", weight=700, track=0.3) + keycap(x0 + 62, 7.7, "Instance", 2.3, "end"))
    o.append(T(x0 + 4, 13.6, "The parts of the song", 3.0, SOFT))
    for i in range(5):
        cur = i == 1
        o.append(R(x0 + 4 + i * 11.8, 18, 11, 9.6, "#2a2f39" if cur else PANEL2, "#fff" if cur else "none", 0.4, 0.7))
        o.append(T(x0 + 5 + i * 11.8, 22, str(i + 1), 2.6, "#fff", weight=600) + T(x0 + 5 + i * 11.8, 25.8, names[i], 2.6, TEXT))
    o.append('<path d="M%.2f 27.6 v3.4" stroke="#fff" stroke-width=".4" fill="none"/>' % (x0 + 21.3))
    o.append(R(x0 + 4, 31, 58, 23.5, "#0b0c0f", "#fff", 0.3, 0.8))
    o.append(T(x0 + 6, 35.6, "ARRANGEMENT OF VERSE", 2.4, SOFT, weight=600, track=0.2) + keycap(x0 + 60.4, 35.7, "Scene", 2.2, "end"))
    spans = [(0, 8), (0, 8), (0, 4), (4, 8), (2, 6)]
    for t, (a, b) in enumerate(spans):
        o.append(R(x0 + 6 + a * 6.75, 38.8 + t * 3, (b - a) * 6.75 - 0.6, 2, TRACKS[t], rx=0.3))
    for b in range(9):
        o.append('<line x1="%.2f" y1="38" x2="%.2f" y2="53.4" stroke="#3b414d" stroke-width=".15"/>' % (x0 + 5.7 + b * 6.75, x0 + 5.7 + b * 6.75))
    o.append(T(x0 + 4, 60, "Each sequence has a timeline:", 3.0, TEXT) + T(x0 + 4, 64.5, "a lane for each track, bar by bar.", 3.0, TEXT))
    # song
    x1 = 126
    o.append(R(x1, 0, 52, H, PANEL, rx=1.4) + T(x1 + 4, 8, "SONG", 3.6, "#fff", weight=700, track=0.3) + keycap(x1 + 48, 7.7, "Shift + Instance", 2.3, "end"))
    o.append(T(x1 + 4, 13.6, "Sequences in order", 3.0, SOFT))
    steps = [("Intro", 1), ("Verse", 2), ("Chorus", 1), ("Verse", 1), ("Chorus", 2), ("Break", 1), ("Outro", 1)]
    for i, (n, k) in enumerate(steps):
        y = 18 + i * 5.3
        o.append(R(x1 + 4, y, 44, 4.5, PANEL2, rx=0.6))
        o.append(T(x1 + 6.4, y + 3.3, "%d" % (i + 1), 2.6, SOFT, weight=600) + T(x1 + 11, y + 3.3, n, 2.9, "#fff") + T(x1 + 46, y + 3.3, "x %d" % k, 2.7, LAV, "end", 600))
    o.append(T(x1 + 4, 60, "Each step plays a sequence", 3.0, TEXT) + T(x1 + 4, 64.5, "as often as its number says.", 3.0, TEXT))
    o.append(arrow(52.3, 42, 59.6, 42, "#fff", 0.45) + arrow(122.3, 23, 129.6, 23, "#fff", 0.45))
    return svg(W, H, "".join(o))


def signal_svg():
    W, H = 178.0, 56.0
    o = [R(0, 0, W, H, PANEL, rx=1.4)]
    o.append(R(4, 4, 122, 25, "none", LINE2, 0.3, 1.2) + T(7.5, 9.4, "ONE TRACK", 2.5, SOFT, weight=600, track=0.25))

    def box(x, y, w, title, sub, color="#fff"):
        return (R(x, y, w, 13, PANEL2, color, 0.35, 0.8) + T(x + w / 2, y + 5.6, title, 3.2, "#fff", "middle", 600) + T(x + w / 2, y + 10.2, sub, 2.8, SOFT, "middle"))

    o.append(box(8, 12.5, 34, "SOUND", "kit, instrument, input"))
    o.append(box(48, 12.5, 34, "EFFECTS 1–4", "Effects page"))
    o.append(box(88, 12.5, 34, "VOLUME, PAN", "Track and Mixer pages"))
    o.append(arrow(42, 19, 48, 19) + arrow(82, 19, 88, 19))
    o.append(box(140, 12.5, 34, "OUT 1/2", "or a submix, an output"))
    o.append(arrow(126, 19, 140, 19, "#fff", 0.45))
    o.append(box(48, 38.5, 34, "SENDS 1–4", "Mixer: the Send rows", LAV))
    o.append(box(88, 38.5, 34, "RETURNS 1–4", "four effects each", LAV))
    o.append('<path d="M65 29 v5" stroke="%s" stroke-width=".4" fill="none"/>' % LAV + arrow(65, 33, 65, 38.5, LAV, 0.4))
    o.append(arrow(82, 45, 88, 45, LAV, 0.4))
    o.append('<path d="M122 45 h35 v-15" stroke="%s" stroke-width=".4" fill="none"/>' % LAV + arrow(157, 31, 157, 25.5, LAV, 0.4))
    return svg(W, H, "".join(o))


def strip_svg():
    W, H = 178.0, 34.0
    o = []
    cw = 56.4

    def card(i, title, sub):
        x = i * (cw + 4.4)
        return x, R(x, 0, cw, H, PANEL, rx=1.4) + T(x + 4, 7.6, title, 3.0, "#fff", weight=700, track=0.15) + T(x + 4, 12.6, sub, 2.9, SOFT)

    x, s = card(0, "DRUM TRACK: ROLL", "Repeats the pads you hold")
    o.append(s + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1))
    for j, d in enumerate(("1/8", "1/16", "1/32", "1/64")):
        zw = (cw - 8) / 4
        if j:
            o.append('<line x1="%.2f" y1="17.5" x2="%.2f" y2="22.9" stroke="%s" stroke-width=".25"/>' % (x + 4 + j * zw, x + 4 + j * zw, LINE2))
        o.append(T(x + 4 + (j + 0.5) * zw, 28.8, d, 3.0, "#fff", "middle", 600))
    o.append('<circle cx="%.2f" cy="20.2" r="1.6" fill="#fff"/>' % (x + 4 + 1.5 * (cw - 8) / 4))
    x, s = card(1, "OTHER TRACKS: FADER", "Moves the knob you touched last")
    o.append(s + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1) + R(x + 4, 17.5, (cw - 8) * 0.62, 5.4, RED, rx=1))
    o.append('<circle cx="%.2f" cy="20.2" r="1.6" fill="#fff"/>' % (x + 4 + (cw - 8) * 0.62))
    o.append(T(x + 4, 28.8, "low", 2.9, SOFT) + T(x + cw - 4, 28.8, "high", 2.9, SOFT, "end"))
    x, s = card(2, "WITH SHIFT: POSITION", "Moves the playhead")
    o.append(s + R(x + 4, 17.5, cw - 8, 5.4, "#0b0c0f", LINE2, 0.25, 1))
    o.append(R(x + 4 + (cw - 8) * 0.38 - 0.4, 16.4, 0.8, 7.6, GREEN, rx=0.2))
    o.append(T(x + 4, 28.8, "start", 2.9, SOFT) + T(x + cw - 4, 28.8, "end", 2.9, SOFT, "end"))
    return svg(W, H, "".join(o))


def keylights_svg():
    W, H = 178.0, 40.0
    lights = {}
    for k in range(25):
        if k % 12 == 0:
            lights[k] = (RED, "diamond")
        elif k in (15, 19):
            lights[k] = (GREEN, "dot")
        elif k % 12 in (2, 3, 5, 7, 8, 10):
            lights[k] = (YELLOW, "ring")
    o = R(0, 0, W, H, PANEL, rx=1.4) + R(5, 5.4, 100, 3.8, "#0b0c0f", rx=0.4) + keys_svg(5, 11, 100, 24, 15, lights, 7.3)
    lx = 114
    legend = [('<path d="M%.2f 8.3 l1.3 1.3 l-1.3 1.3 l-1.3 -1.3z" fill="%s"/>' % (lx, RED), "Red diamond", "The root of the scale"),
              ('<circle cx="%.2f" cy="17.9" r=".85" fill="none" stroke="%s" stroke-width=".4"/>' % (lx, YELLOW), "Yellow ring", "A note of the scale"),
              ('<circle cx="%.2f" cy="26.2" r="1.15" fill="%s"/>' % (lx, GREEN), "Green dot", "A note that sounds"),
              ("", "No light", "A note outside the scale")]
    for i, (shape, a, b) in enumerate(legend):
        y = 10.7 + i * 8.3
        o += shape + T(lx + 4, y, a, 3.0, "#fff", weight=600) + T(lx + 27, y, b, 3.0, SOFT)
    return svg(W, H, o)


def folder_html():
    files = ["kompleteKontrolS61.ini", "kompleteKontrolS61.lua", "kompleteKontrolS61Controls.ini", "kompleteKontrolS61Controls.lua",
             "LICENSE", "OFL-TitilliumWeb.txt", "libs61launch.so", "s61helper"]
    return ('<div class="tree"><div class="dir">MPC Documents</div><div class="in"><div class="dir">Devices</div><div class="in">'
            '<div class="dir">Komplete-Kontrol-S61-MK2</div><div class="in">%s</div></div></div></div>' % "".join('<div class="file">%s</div>' % f for f in files))


def pagemap_html(book):
    cards = [("Track", "Track page", "The current track on the knobs", "Track View", "tracks", 0), ("Browser", "Sound list", "Again: the MPC's Browser", "Save the project", "sounds", 1),
             ("Plug-in", "Settings", "Plugin, sound, or effect", "Q-Links window", "plugin", 2), ("Mixer", "Mixer page", "With the MPC's Track Mixer", "Out 1/2, or Pad Mixer", "mixer", 3),
             ("Scene", "Arrange", "The timeline", "Clips", "arrange", 4), ("Pattern", "Notes", "With the MPC's Grid View", "Step Sequencer", "notes", 5),
             ("Instance", "Sequences", "With Next Sequence", "Song", "sequences", 6), ("MIDI", "Sampler", "The MPC's own page", "Sample Edit", "mpcpages", 7),
             ("Setup", "Options", "Seven tabs", "MPC Menu", "setup", 2)]
    o = ['<div class="map"><div class="card wide"><div><kbd>Page</kbd></div><div class="pages">'
         '<span>TRACK<i>Preset, volume, pan, monitor, sends</i></span><span>EFFECTS<i>Four slots</i></span><span>Q-LINKS 1-8<i>The first eight</i></span><span>Q-LINKS 9-16<i>The other eight</i></span></div></div>']
    for key, to, sub, shift, ref, c in cards:
        o.append('<div class="card" style="--c:%s"><kbd>%s</kbd><div class="to">%s</div><div class="sub">%s. %s</div><div class="sh"><kbd>Shift</kbd> <b>%s</b></div></div>'
                 % (TRACKS[c], key, to, sub, book.pageref(ref).capitalize(), shift))
    o.append("</div>")
    return "".join(o)


FIGS = {"keyboard": lambda b: keyboard_svg(), "encoder": lambda b: encoder_svg(),
        "structure": lambda b: structure_svg(), "signal": lambda b: signal_svg(), "strip": lambda b: strip_svg(), "keylights": lambda b: keylights_svg(),
        "folder": lambda b: folder_html(), "pagemap": pagemap_html}
FLOATS = {"folder"}


# --------------------------------------------------------------------------------------------
# The text
# --------------------------------------------------------------------------------------------
def slug(s):
    return re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-")


class Book:
    def __init__(self, dest_pages):
        self.dest_pages = dest_pages
        self.chapters = []
        self.ids = set()
        self.refs = set()
        self.keys = set()
        self.figs = 0

    def pageref(self, ident):
        self.refs.add(ident)
        n = self.dest_pages.get(ident)
        return '<a class="pg" href="#%s">page %s</a>' % (ident, n if n else "00")

    def inline(self, s):
        s = esc(s)

        def key(m):
            name = m.group(1)
            if name not in BUTTONS:
                die("manual.md: [[%s]] is no button of the S61" % name)
            self.keys.add(name)
            return "<kbd>%s</kbd>" % name

        s = re.sub(r"\[\[([^\]]+)\]\]", key, s)
        s = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", s)
        s = re.sub(r"`([^`]+)`", r"<code>\1</code>", s)
        s = re.sub(r"\{p:([\w-]+)\}", lambda m: self.pageref(m.group(1)), s)
        return s

    def table(self, rows, widths):
        cells = [[c.strip() for c in r.strip().strip("|").split("|")] for r in rows if not re.match(r"^\|[\s:|-]+\|$", r.strip())]
        head, body = cells[0], cells[1:]
        o = ['<table class="%s">' % ("keep" if len(body) <= 6 else "long")]
        if widths:
            o.append("<colgroup>%s</colgroup>" % "".join('<col style="width:%s%%">' % w for w in widths))
        o.append("<thead><tr>%s</tr></thead><tbody>" % "".join("<th>%s</th>" % self.inline(c) for c in head))
        for r in body:
            group = len(head) == 3 and head[0] == "Tab" and r[0] != ""
            o.append("<tr%s>%s</tr>" % (' class="group"' if group else "", "".join("<td>%s</td>" % self.inline(c) for c in r)))
        o.append("</tbody></table>")
        return "".join(o)

    def render(self, text):
        lines = text.split("\n")
        o, i, widths, open_section = [], 0, None, False
        while i < len(lines):
            l = lines[i].rstrip()
            if not l.strip():
                i += 1
            elif l.startswith("# "):
                parts = [p.strip() for p in l[2:].split("|")]
                if len(parts) != 3:
                    die("manual.md: a chapter needs '# id | Title | Summary': %s" % l)
                ident, title, summary = parts
                self.ids.add(ident)
                self.chapters.append({"id": ident, "title": title, "summary": summary})
                n = len(self.chapters)
                if open_section:
                    o.append("</section>")
                open_section = True
                o.append('<section class="chapter" id="%s"><header class="band"><div class="strip">%s</div><div class="in"><div class="no">%02d</div><div><h1>%s</h1><p>%s</p></div></div></header>'
                         % (ident, "".join('<i style="background:%s"></i>' % c for c in TRACKS), n, self.inline(title), self.inline(summary)))
                i += 1
            elif l.startswith("## ") or l.startswith("### "):
                level = 2 if l.startswith("## ") else 3
                m = re.match(r"^#+ (.*?)(?:\s*\{#([\w-]+)\})?$", l)
                ident = m.group(2) or slug(m.group(1))
                if ident in self.ids:
                    die("manual.md: two headings have the id %s" % ident)
                self.ids.add(ident)
                o.append('<h%d id="%s">%s</h%d>' % (level, ident, self.inline(m.group(1)), level))
                i += 1
            elif l.startswith("@screen "):
                key, _, caption = l[8:].partition("|")
                key = key.strip()
                marks, notes = [], []
                i += 1
                while i < len(lines) and lines[i].startswith("@c "):
                    head, _, note = lines[i][3:].partition("|")
                    n, x, y = [int(v) for v in head.split()]
                    marks.append((n, x, y))
                    notes.append("<li><i>%d</i>%s</li>" % (n, self.inline(note.strip())))
                    i += 1
                self.figs += 1
                o.append('<figure class="shot">%s<figcaption>%s</figcaption>%s</figure>'
                         % (screens_html(key, marks), self.inline(caption.strip()), '<ol class="legend">%s</ol>' % "".join(notes) if notes else ""))
            elif l.startswith("@fig "):
                name, _, caption = l[5:].partition("|")
                name = name.strip()
                if name not in FIGS:
                    die("manual.md: no drawing named %s" % name)
                o.append('<figure class="fig%s">%s<figcaption>%s</figcaption></figure>' % (" floatr" if name in FLOATS else "", FIGS[name](self), self.inline(caption.strip())))
                i += 1
            elif l.strip() == "@cols":
                o.append('<div class="twocol">')
                i += 1
            elif l.strip() == "@endcols":
                o.append("</div>")
                i += 1
            elif l.strip() == "@break":
                o.append('<div class="pb"></div>')
                i += 1
            elif l.startswith("{cols:"):
                widths = l[6:].strip(" }").split()
                i += 1
            elif l.startswith("|"):
                rows = []
                while i < len(lines) and lines[i].startswith("|"):
                    rows.append(lines[i])
                    i += 1
                o.append(self.table(rows, widths))
                widths = None
            elif l.startswith("> "):
                tag, _, body = l[2:].partition("|")
                tag = tag.strip()
                if tag not in ("TIP", "NOTE"):
                    die("manual.md: a box starts with TIP or NOTE: %s" % l)
                o.append('<div class="box %s"><span class="tag">%s</span><p>%s</p></div>' % (tag.lower(), tag, self.inline(body.strip())))
                i += 1
            elif l.startswith("- "):
                items = []
                while i < len(lines) and lines[i].startswith("- "):
                    items.append("<li>%s</li>" % self.inline(lines[i][2:].strip()))
                    i += 1
                o.append("<ul>%s</ul>" % "".join(items))
            elif re.match(r"^\d+\. ", l):
                items = []
                while i < len(lines) and re.match(r"^\d+\. ", lines[i]):
                    items.append("<li>%s</li>" % self.inline(re.sub(r"^\d+\. ", "", lines[i]).strip()))
                    i += 1
                o.append('<ol class="steps">%s</ol>' % "".join(items))
            else:
                para = []
                while i < len(lines) and lines[i].strip() and not re.match(r"^(#|@|\||> |- |\d+\. |\{cols:)", lines[i]):
                    para.append(lines[i].strip())
                    i += 1
                joined = " ".join(para)
                o.append("<p%s>%s</p>" % (' class="lead"' if joined.endswith(":") else "", self.inline(joined)))
        if open_section:
            o.append("</section>")
        for i in range(2, len(o)):         # heading, one paragraph, picture: the three stay on one page
            if o[i].startswith("<figure") and o[i - 1].startswith("<p>") and o[i - 2].startswith("<h2"):
                o[i - 1] = '<p class="lead">' + o[i - 1][3:]
        return "\n".join(o)

    def toc_html(self):
        rows = []
        for n, ch in enumerate(self.chapters, 1):
            rows.append('<a href="#%s"><span class="n">%02d</span><span class="t">%s</span><span class="s">%s</span><span class="p">%s</span></a>'
                        % (ch["id"], n, esc(ch["title"]), esc(ch["summary"]), self.dest_pages.get(ch["id"], "")))
        return '<div class="toc">%s</div>' % "".join(rows)


def cover_html():
    strip = "".join('<i style="background:%s"></i>' % c for c in TRACKS)
    return ('<div class="cover"><div class="strip">%s</div><div class="kicker">USER MANUAL</div><h1>S61 <span>and</span> S49 MK2 <span>for</span> MPC</h1>'
            '<div class="lead">Run a standalone MPC from the keyboard: both color screens, every knob and button, the 4-D encoder, the touch strip, and the key lights.</div>'
            '<div class="shots">%s%s</div><div class="by"><span>%s</span><span>%s</span></div><div class="kb">%s</div></div>'
            % (strip, screens_html("clips"), screens_html("mixer"), AUTHOR.upper(), DATE.upper(), cover_keys_svg()))


def cover_keys_svg():
    """The lower edge of the cover: the keys with their lights in the colors of the eight tracks."""
    lights = {}
    for k in range(61):
        lights[k] = (TRACKS[(k * 8) // 61], "bar")
    body = R(0, 0, 210, 4.2, "#0b0c0f", rx=0) + keys_svg(0, 6.4, 210, 44, 36, lights, 2.1)
    return svg(210, 50, body)


# --------------------------------------------------------------------------------------------
# Checks
# --------------------------------------------------------------------------------------------
PASSIVE_OK = {"open"}
IRREGULAR = {"sent", "found", "heard", "brought", "chosen", "driven", "written", "drawn", "hidden", "lost", "led", "run", "fed", "made", "done",
             "given", "taken", "shown", "seen", "known", "built", "held", "kept", "left", "put", "set", "cut", "laid", "spread", "shut", "lit", "read",
             "told", "sung", "said", "meant", "worn"}
BANNED = [r"\bC:[/\\]", r"\b(?:AI|LLM|language model|Claude|ChatGPT)\b", r"\b\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}\b"]


def style_check(blocks):
    for block in blocks:
        plain = re.sub(r"\s+", " ", block).strip()
        plain = re.sub(r"^(\d+\.|-) ", "", plain)
        sentences = [s for s in re.split(r"(?<=[.!?])\s+", plain) if s]
        if len(sentences) > 3 and not block.startswith("|"):
            warn("style: more than three sentences in: %s" % plain[:90])
        for s in sentences:
            for m in re.finditer(r"\b(is|are|was|were|be|been|being|gets|get|got|getting)\s+(?:\w+ly\s+|not\s+|also\s+|still\s+)?(\w+)\b", s, re.I):
                w = m.group(2).lower()
                if (w.endswith("ed") or w in IRREGULAR) and w not in PASSIVE_OK:
                    warn("style passive? '%s' in: %s" % (m.group(0), s[:120]))
            for m in re.finditer(r"\b(\w+ed|%s)\s+by\b" % "|".join(sorted(IRREGULAR)), s, re.I):
                warn("style passive? '%s' in: %s" % (m.group(0), s[:120]))
            if re.search(r"\bnot\b[^.;:]{0,60}?,?\s+but\b", s, re.I) or re.search(r"\brather than\b|\binstead\b|\bmore than just\b|\bwhether you\b|\bso that you can\b", s, re.I):
                warn("style contrast? in: %s" % s[:120])
            if "?" in s and "{" not in s:
                warn("style question? in: %s" % s[:120])
            for pattern in BANNED:
                if re.search(pattern, s):
                    die("manual.md must not print this: %s" % s[:120])


def c_setup_options():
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

    out = []
    for title, option_block in tabs:
        out.append((None, [title]))
        seen = set()
        for symbol in re.findall(r"\bAPP_OPTION_[A-Z0-9_]+\b", option_block):
            if symbol == "APP_OPTION_INDEX_NONE":
                continue
            if symbol not in specs:
                die("helper/app/app_options.c: unknown option symbol %s" % symbol)
            if symbol not in seen:
                seen.add(symbol)
                out.append((specs[symbol], []))
    return out


def checks(text, book):
    errors = []
    plain = re.sub(r"[*`]|\[\[|\]\]", "", text)
    unled = re.sub(r"(?m)(^|\| |^\d+\. |^- |^@c [\d ]+\| )\*\*[^*]{1,40}\.\*\* ", r"\1", text)      # a bold lead-in is a label, not a sentence
    unled = re.sub(r"[*`]|\[\[|\]\]", "", unled)
    for name, choices in c_setup_options():
        if name is None:
            if "**%s**" % choices[0] not in text:
                errors.append("manual.md has no row for the Setup tab '%s'" % choices[0])
            continue
        row = [l for l in plain.split("\n") if l.startswith("|") and l.count("|") == 4 and l.split("|")[2].strip() == name]
        if not row:
            errors.append("manual.md has no row for the Setup option '%s'" % name)
            continue
        for c in choices:
            if c.lower() not in row[0].lower():
                errors.append("the Setup option '%s' lacks the choice '%s'" % (name, c))
    for ref in book.refs:
        if ref not in book.ids:
            errors.append("{p:%s} points nowhere" % ref)
    for b in BUTTONS:
        if b not in book.keys:
            errors.append("the manual never shows the button [[%s]]" % b)
    for f in sorted(os.listdir(IMG)):
        if f.startswith("scr-") and f[4:-4] not in USED:
            warn("manual/img/%s is not in the manual" % f)
    if "independent project" not in plain or "MIT" not in plain:
        errors.append("the credits must name the MIT license and say that this is an independent project")
    if errors:
        die(errors)
    blocks = []
    for b in re.split(r"\n\s*\n", unled):
        for l in b.split("\n"):
            if l.startswith("|"):
                blocks += [c for c in l.strip("|").split("|") if not re.match(r"^[\s:-]*$", c)]
            elif re.match(r"^(@c |@screen |@fig |> |- |\d+\. |#)", l):
                blocks.append(l.split("|", 1)[-1] if l[0] in "@>#" else l)
        rest = " ".join(l for l in b.split("\n") if not re.match(r"^(\||@|> |- |\d+\. |#|\{cols)", l))
        if rest.strip():
            blocks.append(rest)
    style_check(blocks)


# --------------------------------------------------------------------------------------------
# PDF (Chrome, Edge or Chromium, headless)
# --------------------------------------------------------------------------------------------
def find_browser(explicit):
    cands = [c for c in (explicit, os.environ.get("S61_MANUAL_BROWSER")) if c]
    if sys.platform == "win32":
        for base in (os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)"), os.environ.get("LOCALAPPDATA")):
            if base:
                cands.append(os.path.join(base, "Google", "Chrome", "Application", "chrome.exe"))
                cands.append(os.path.join(base, "Microsoft", "Edge", "Application", "msedge.exe"))
    elif sys.platform == "darwin":
        cands += ["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge",
                  "/Applications/Chromium.app/Contents/MacOS/Chromium"]
    for name in ("chrome", "google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "msedge", "microsoft-edge"):
        w = shutil.which(name)
        if w:
            cands.append(w)
    for c in cands:
        if c and os.path.isfile(c.strip('"')):
            return c.strip('"')
    die("no Chrome, Edge or Chromium found. Name one with --browser PATH; --html-only skips the PDF.")


def print_pdf(browser, html_path, pdf_path):
    profile = tempfile.mkdtemp(prefix="s61-manual-browser-")
    tmp_pdf = pdf_path + ".tmp"
    url = "file:///" + html_path.replace(os.sep, "/").lstrip("/").replace(" ", "%20")
    try:
        last = ""
        for headless in ("--headless=new", "--headless"):
            if os.path.exists(tmp_pdf):
                os.remove(tmp_pdf)
            cmd = [browser, headless, "--disable-gpu", "--no-first-run", "--disable-extensions", "--no-pdf-header-footer", "--generate-pdf-document-outline",
                   "--user-data-dir=" + profile, "--print-to-pdf=" + tmp_pdf, url]
            try:
                r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=300)
                last = r.stdout.decode("utf-8", "replace")[-600:]
            except subprocess.TimeoutExpired:
                last = "timed out after 300 s"
            if os.path.isfile(tmp_pdf) and os.path.getsize(tmp_pdf) > 1000:
                with open(tmp_pdf, "rb") as f:
                    data = f.read()
                if data[:5] == b"%PDF-":
                    try:
                        os.replace(tmp_pdf, pdf_path)
                    except OSError as e:
                        die("cannot write %s (%s). Is the PDF open in a viewer?" % (pdf_path, e))
                    return data
        die("the browser made no PDF (%s). Its last words: %s" % (browser, last.strip() or "none"))
    finally:
        shutil.rmtree(profile, ignore_errors=True)
        if os.path.exists(tmp_pdf):
            try:
                os.remove(tmp_pdf)
            except OSError:
                pass


def pdf_pages_of_dests(data):
    """The page of every named destination, read back from the PDF: {id: page}, and the page count."""
    try:
        objs = {int(m.group(1)): m.group(2) for m in re.finditer(rb"(\d+) 0 obj\s*(<<.*?>>)\s*(?:stream|endobj)", data, re.S)}
        cat = [b for b in objs.values() if re.search(rb"/Type\s*/Catalog", b)][0]
        root = int(re.search(rb"/Pages (\d+) 0 R", cat).group(1))
        order = []

        def walk(n):
            body = objs[n]
            if re.search(rb"/Type\s*/Pages", body):
                for kid in re.findall(rb"(\d+) 0 R", re.search(rb"/Kids\s*\[(.*?)\]", body, re.S).group(1)):
                    walk(int(kid))
            else:
                order.append(n)

        walk(root)
        dests = {}
        m = re.search(rb"/Dests (\d+) 0 R", cat)
        if m:
            for name, page in re.findall(rb"/([^\s/\[\]<>]+)\s*\[\s*(\d+) 0 R", objs[int(m.group(1))]):
                if int(page) in order:
                    dests[name.decode("latin-1")] = order.index(int(page)) + 1
        return dests, len(order)
    except Exception:  # noqa: BLE001
        return {}, 0


# --------------------------------------------------------------------------------------------
def build_html(css, dest_pages):
    text = re.sub(r"<!--.*?-->", "", read(os.path.join(MANUAL, "manual.md")), flags=re.S)
    book = Book(dest_pages)
    body = book.render(text)
    contents = ('<section class="contents"><header class="band"><div class="strip">%s</div><div class="in"><div class="no">00</div><div><h1>Contents</h1>'
                '<p>The chapters follow the way a song grows. Every entry is a link.</p></div></div></header>%s</section>'
                % ("".join('<i style="background:%s"></i>' % c for c in TRACKS), book.toc_html()))
    page = ('<!doctype html>\n<html lang="en"><head><meta charset="utf-8"><title>%s</title>\n<meta name="author" content="%s">\n'
            '<!-- Written by tools/make_manual.py. Do not edit: change manual/manual.md or manual/manual.css and run it again. -->\n'
            '<style>\n%s\n</style></head><body>\n%s\n%s\n%s\n</body></html>\n' % (esc(TITLE), esc(AUTHOR), css, cover_html(), contents, body))
    return page, book, text


def main():
    ap = argparse.ArgumentParser(description="Build the S61 MK2 for MPC user manual.")
    ap.add_argument("--html-only", action="store_true")
    ap.add_argument("--browser")
    args = ap.parse_args()
    fonts = os.path.join(MANUAL, "fonts")
    tokens = {"font_regular": b64(os.path.join(fonts, "TitilliumWeb-Regular.ttf")), "font_semibold": b64(os.path.join(fonts, "TitilliumWeb-SemiBold.ttf")),
              "font_bold": b64(os.path.join(fonts, "TitilliumWeb-Bold.ttf")),
              "strip": ", ".join("%s %g%% %g%%" % (c, i * 12.5, (i + 1) * 12.5) for i, c in enumerate(TRACKS))}
    css = re.sub(r"\{\{(\w+)\}\}", lambda m: tokens[m.group(1)], read(os.path.join(MANUAL, "manual.css")))
    page, book, text = build_html(css, {})
    checks(text, book)
    with open(OUT_HTML, "w", encoding="utf-8", newline="\n") as f:
        f.write(page)
    print("make_manual: wrote %s" % os.path.relpath(OUT_HTML, PROJECT))
    if not args.html_only:
        browser = find_browser(args.browser)
        data = print_pdf(browser, OUT_HTML, OUT_PDF)
        pages = 0
        for _ in range(3):                 # the page numbers in the contents and in the text settle in a pass or two
            dests, pages = pdf_pages_of_dests(data)
            wanted = [ch["id"] for ch in book.chapters] + sorted(book.refs)
            if not all(w in dests for w in wanted):
                warn("could not read every page number back from the PDF: %s" % ", ".join(w for w in wanted if w not in dests))
            known = {k: str(v) for k, v in dests.items()}
            if known == {k: str(v) for k, v in book.dest_pages.items()}:
                break
            page, book, text = build_html(css, known)
            with open(OUT_HTML, "w", encoding="utf-8", newline="\n") as f:
                f.write(page)
            data = print_pdf(browser, OUT_HTML, OUT_PDF)
        else:
            warn("the page numbers still moved after three passes: run again")
        print("make_manual: wrote %s (%d pages, %.1f MB)" % (os.path.relpath(OUT_PDF, PROJECT), pages, os.path.getsize(OUT_PDF) / 1048576.0))
    print("make_manual: %d chapters, %d pictures of the screens" % (len(book.chapters), len(USED)))
    if WARNINGS:
        print("make_manual: %d warning(s), listed above." % len(WARNINGS))


if __name__ == "__main__":
    main()

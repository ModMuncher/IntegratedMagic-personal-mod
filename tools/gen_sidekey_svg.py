#!/usr/bin/env python3
"""Compose M4 / M5 single-keycap SVGs from the existing M and 4/5 keycap art.

The icon pack draws every cap as three fills (outer ring #353535, inner plate
#595959 with the legend punched out, legend #cdcdcd) plus two strokes.  To make
a cap whose legend reads "M4" / "M5" we keep the cap geometry verbatim and
re-draw both legends scaled down, side by side, centred on the plate.
"""
import re
import sys

SRC_DIR = sys.argv[1] if len(sys.argv) > 1 else "."
OUT_DIR = sys.argv[2] if len(sys.argv) > 2 else "."

SCALE = 0.70
GAP = 2.6          # gap between the two legends, in inner (pre-transform) units
CENTER_X = 53.0    # plate centre
CENTER_Y = 51.2    # legend vertical centre of the original single-char caps

NUM = re.compile(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")
CMD = re.compile(r"[MmLlHhVvCcSsQqTtAaZz]")


def path_bbox(d):
    """Approximate bbox of an SVG path (curve control points included)."""
    toks = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", d)
    xs, ys = [], []
    cx = cy = sx = sy = 0.0
    cmd = None
    i = 0
    arity = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2, "A": 7, "Z": 0}
    while i < len(toks):
        t = toks[i]
        if CMD.fullmatch(t):
            cmd = t
            i += 1
            if cmd in "Zz":
                cx, cy = sx, sy
                continue
            if cmd in "Mm":
                # first pair is a move, following pairs are implicit lineto
                rel = cmd == "m"
                x = float(toks[i]); y = float(toks[i + 1]); i += 2
                cx, cy = (cx + x, cy + y) if rel else (x, y)
                sx, sy = cx, cy
                xs.append(cx); ys.append(cy)
                cmd = "l" if rel else "L"
            continue
        n = arity[cmd.upper()]
        if n == 0:
            i += 1
            continue
        vals = [float(v) for v in toks[i:i + n]]
        i += n
        rel = cmd.islower()
        u = cmd.upper()
        if u == "H":
            cx = cx + vals[0] if rel else vals[0]
        elif u == "V":
            cy = cy + vals[0] if rel else vals[0]
        elif u in ("M", "L", "T"):
            x, y = vals
            cx, cy = (cx + x, cy + y) if rel else (x, y)
        elif u in ("C", "S", "Q"):
            for k in range(0, n, 2):
                x, y = vals[k], vals[k + 1]
                xs.append(cx + x if rel else x)
                ys.append(cy + y if rel else y)
            x, y = vals[-2], vals[-1]
            cx, cy = (cx + x, cy + y) if rel else (x, y)
        elif u == "A":
            x, y = vals[5], vals[6]
            cx, cy = (cx + x, cy + y) if rel else (x, y)
        xs.append(cx); ys.append(cy)
    return min(xs), min(ys), max(xs), max(ys)


def extract(path):
    """Return (outer, plate, hole, glyph, outer_stroke, inner_stroke) d strings."""
    text = open(path, encoding="utf-8").read()
    parts = {}
    for m in re.finditer(r"<path\b([^>]*)>", text, re.S):
        block = m.group(1)
        dm = re.search(r'(?:^|\s)d="([^"]+)"', block, re.S)
        if not dm:
            continue
        d = dm.group(1)
        fill = re.search(r'(?:^|\s)fill="([^"]+)"', block)
        stroke = re.search(r'(?:^|\s)stroke="([^"]+)"', block)
        if fill and fill.group(1) == "#353535":
            parts["outer"] = d
        elif fill and fill.group(1) == "#595959":
            parts["plate_raw"] = d
        elif fill and fill.group(1) == "#cdcdcd":
            parts["glyph"] = d
        elif stroke and stroke.group(1) == "#1d1d1d":
            parts["outer_stroke"] = d
        elif stroke and stroke.group(1) == "#696969":
            parts["inner_stroke"] = d
    plate_raw = parts["plate_raw"]
    idx = plate_raw.rindex("H 55.4")
    parts["plate"] = plate_raw[: idx + len("H 55.4")]
    parts["hole"] = plate_raw[idx + len("H 55.4"):].strip()
    return parts


TEMPLATE = """<?xml version="1.0" encoding="UTF-8" standalone="no"?>
<!-- Created with Inkscape (http://www.inkscape.org/) -->
<!-- Legend composed from the stock M and {digit} keycap art: same cap, same colours,
     both glyphs scaled by {scale} and centred as a single two-character legend. -->
<svg
   width="100"
   height="100"
   viewBox="0 0 26.458333 26.458333"
   version="1.1"
   id="svgBadge{digit}"
   xmlns="http://www.w3.org/2000/svg"
   xmlns:svg="http://www.w3.org/2000/svg">
  <g id="layer1">
    <g id="gBadge{digit}" transform="matrix(0.35802887,0,0,0.35802887,-4.8512911,-4.8358064)">
      <path fill="#353535" stroke="none" d="{outer}" />
      <path fill="#595959" stroke="none" d="{plate} z" />
      <path fill="#cdcdcd" stroke="none" transform="translate({gmx},{gmy}) scale({scale})" d="{glyph_m}" stroke="#353535" stroke-width="2.2" stroke-linejoin="round" />
      <path fill="#cdcdcd" stroke="none" transform="translate({gdx},{gdy}) scale({scale})" d="{glyph_d}" stroke="#353535" stroke-width="2.2" stroke-linejoin="round" />
      <path stroke="#1d1d1d" stroke-width="5" stroke-linejoin="round" stroke-linecap="round" fill="none" d="{outer_stroke}" />
      <path stroke="#696969" stroke-width="4" stroke-linejoin="round" stroke-linecap="round" fill="none" d="{inner_stroke}" />
    </g>
  </g>
</svg>
"""


def compose(digit):
    m = extract(f"{SRC_DIR}/M_Key_Dark.svg")
    d = extract(f"{SRC_DIR}/{digit}_Key_Dark.svg")

    mx0, my0, mx1, my1 = path_bbox(m["glyph"])
    dx0, dy0, dx1, dy1 = path_bbox(d["glyph"])
    total_w = (mx1 - mx0 + GAP + dx1 - dx0) * SCALE
    left = CENTER_X - total_w / 2.0
    top = CENTER_Y - (my1 - my0) * SCALE / 2.0

    gmx = left - mx0 * SCALE
    gmy = top - my0 * SCALE
    gdx = left + (mx1 - mx0 + GAP) * SCALE - dx0 * SCALE
    gdy = top - dy0 * SCALE

    # The legend hole sits a hair outside the glyph; shifting it by the same
    # amount keeps the original dark rim concentric.
    hmx, hmy = gmx, gmy
    hdx, hdy = gdx, gdy

    out = TEMPLATE.format(
        digit=digit, scale=f"{SCALE:g}",
        outer=m["outer"], plate=m["plate"],
        hole_m=m["hole"], hole_d=d["hole"],
        glyph_m=m["glyph"], glyph_d=d["glyph"],
        outer_stroke=m["outer_stroke"], inner_stroke=m["inner_stroke"],
        gmx=f"{gmx:.4f}", gmy=f"{gmy:.4f}", gdx=f"{gdx:.4f}", gdy=f"{gdy:.4f}",
        hmx=f"{hmx:.4f}", hmy=f"{hmy:.4f}", hdx=f"{hdx:.4f}", hdy=f"{hdy:.4f}",
    )
    name = f"{OUT_DIR}/M{digit}_Key_Dark.svg"
    with open(name, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(out)
    print(f"wrote {name}: M bbox={(mx0, my0, mx1, my1)} {digit} bbox={(dx0, dy0, dx1, dy1)}")


for ch in ("4", "5"):
    compose(ch)

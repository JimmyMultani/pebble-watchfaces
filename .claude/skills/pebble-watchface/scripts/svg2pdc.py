#!/usr/bin/env python3
"""Convert a simple line-art SVG icon into a Pebble Draw Command (.pdc) image.

Minimal Python 3 port of Pebble Technology's original svg2pdc.py
(pebble-examples/cards-example/tools/svg2pdc.py, 2015), scoped down to what
pebble-dev/iconography's weather icons actually use: <line>, <polyline>, and
<polygon> elements on a single-layer canvas (no groups, no bezier curves, no
transforms). Extend element support here if a future icon needs <path>/<rect>/
<circle>.

Each SVG element becomes exactly one PRECISE Path draw command (type 3),
carrying its stroke-width straight from the SVG and letting Pebble's own
firmware draw both the fill and the stroke -- no manual "stroke swept into
fill geometry" reconstruction. Two earlier approaches were tried on this
icon set and abandoned before landing here:
  - Plain (non-precise) runtime stroke: this was the very first approach,
    and looked reasonable until weather-cloudy.pdc's two separate cloud
    puffs (3 SVG units apart) rendered touching. The cause was
    misdiagnosed at the time as prv_adjust_stroked_line_width in
    graphics_line.c rounding even runtime stroke widths up to odd --
    which is real, but turned out to be irrelevant here: that quantizer
    is in the plain-line-drawing path, not the one PDC precise-path
    commands use (see below).
  - Manual stroke-to-fill (a rectangle "capsule" per segment plus a square
    or miter-wedge joint at every vertex, all emitted as plain Path fills
    with no runtime stroke): built to route around the above
    misdiagnosis. It mostly worked but fought an unwinnable two-sided
    tradeoff -- thick enough to avoid the firmware's non-AA fill inset
    dropping thin quads/wedges (see gpath_draw_filled_with_cb in gpath.c)
    versus thin enough to match the source SVGs' actual line weight and
    keep close geometry from visually merging -- and every joint style
    (circle/square/wedge) had its own failure mode (integer-radius floor,
    angle-dependent gaps, angle-dependent sliver thinning). Comparing a
    render of the generated geometry against the source SVGs (all 8
    icons, not just the ones that had touched) showed it was
    measurably distorting proportions to fight that tradeoff.
  - The fix came from comparing against a real published watchface's own
    .pdc resources (freakified/TimeStylePebble, resources/data): they use
    plain type-3 precise-path commands with stroke_width taken directly
    from the source art (2, unmodified) and *both* fill_color and
    stroke_color set, so firmware draws the fill and strokes the outline
    in one command -- no manual joint geometry at all, because Pebble's
    own precise-path stroker already handles joins correctly. The
    earlier "precise fill truncates via raw_value >> 3" finding (in
    gpath_fill_precise_internal) is real but doesn't matter here: it's a
    fixed, consistent floor applied uniformly to every command, so nothing
    misaligns against itself the way it did when this script was mixing
    precise quads with plain-rounded joint circles.

Colors are intentionally NOT read from the SVG. Every command is emitted
with a solid placeholder fill AND stroke -- these icons are meant to render
as pure outline glyphs recolored at runtime via gdraw_command_set_fill_color
/ gdraw_command_set_stroke_color (see retint_icons() in main.c), so baking
in a specific color here would just be overwritten anyway.

Every coordinate is checked against the precise format's 1/8-unit grid
(warn_if_off_precise_grid) and a warning printed if a point doesn't land on
it exactly, mirroring the original script's own point validation -- current
pebble-dev/iconography coordinates are all whole numbers so this never
fires today, but it's a safety net for whatever source art issues #41-43
end up using.
"""

import argparse
import math
import struct
import xml.etree.ElementTree as ET

XMLNS = "{http://www.w3.org/2000/svg}"

DRAW_COMMAND_VERSION = 1
DRAW_COMMAND_TYPE_PRECISE_PATH = 3

FILL_COLOR_PLACEHOLDER = 0xC0  # full-alpha black; overwritten at runtime
STROKE_COLOR_PLACEHOLDER = 0xC0  # same -- overwritten at runtime


def round_half_away_from_zero(v: float) -> int:
    # The original (Python 2) svg2pdc.py relied on round() always rounding
    # half-away-from-zero, plus a sys.float_info.epsilon nudge to fix up
    # negative numbers. Python 3's round() is round-half-to-even instead,
    # and that epsilon (~2.22e-16, sized for values near magnitude 1) is
    # far too small to break a tie at icon-coordinate magnitudes like 18.5
    # or 23.5 -- so a naive round(v + epsilon) silently snapped roughly
    # half the vertices to the wrong side, warping every icon's outline.
    # Implementing the rounding mode explicitly avoids relying on float
    # precision entirely.
    return math.floor(v + 0.5) if v >= 0 else math.ceil(v - 0.5)


def to_precise_coord(v: float) -> int:
    # Matches the original script's precise-coordinate transform: shift by
    # -0.5 (aligns a stroke's centerline to render through pixel centers,
    # same reasoning as the plain-path transform), then scale by 8 for
    # PDC's 3-bit fixed-point precise coordinates, then round.
    return round_half_away_from_zero((v - 0.5) * 8)


def warn_if_off_precise_grid(v: float, label: str) -> None:
    # The original script snaps every point to the nearest 1/8-unit grid
    # position and prints a warning if that shifted the point, so a
    # malformed or unexpectedly fractional SVG coordinate degrades visibly
    # (console warning) instead of silently rounding away. All of
    # pebble-dev/iconography's current icons use whole-number coordinates,
    # so this never fires today -- it's here for whatever SVG issues
    # #41-43 end up sourcing, which haven't been vetted by hand yet.
    nearest = round(v * 8) / 8
    if abs(nearest - v) > 1e-9:
        print(f"warning: {label}={v} is off the precise coordinate grid (nearest supported: {nearest})")


def get_viewbox_size(root):
    view_box = root.get("viewBox")
    if view_box:
        _, _, w, h = view_box.split()
        return float(w), float(h)
    return float(root.get("width")), float(root.get("height"))


def parse_points(el):
    tag = el.tag[len(XMLNS):]
    if tag == "line":
        return [
            (float(el.get("x1")), float(el.get("y1"))),
            (float(el.get("x2")), float(el.get("y2"))),
        ]
    if tag in ("polyline", "polygon"):
        points = []
        for pair in el.get("points").split():
            x, y = pair.split(",")
            points.append((float(x), float(y)))
        return points
    raise ValueError(f"Unsupported element: <{tag}>")


def serialize_path(points, path_open, stroke_width):
    body = struct.pack(
        "<BBBBBBB",
        DRAW_COMMAND_TYPE_PRECISE_PATH,
        0,  # flags
        STROKE_COLOR_PLACEHOLDER,
        stroke_width,
        FILL_COLOR_PLACEHOLDER,
        1 if path_open else 0,
        0,  # unused byte in path command
    )
    body += struct.pack("<H", len(points))
    for x, y in points:
        body += struct.pack("<hh", to_precise_coord(x), to_precise_coord(y))
    return body


def convert(svg_path):
    root = ET.parse(svg_path).getroot()
    width, height = get_viewbox_size(root)

    commands = []
    for el in root:
        tag = el.tag[len(XMLNS):]
        if tag not in ("line", "polyline", "polygon"):
            continue
        if el.get("display") == "none":
            continue
        points = parse_points(el)
        for x, y in points:
            warn_if_off_precise_grid(x, f"{tag} x")
            warn_if_off_precise_grid(y, f"{tag} y")
        # Read directly from the SVG rather than assuming a fixed width --
        # every pebble-dev/iconography weather icon happens to use "2", but
        # hardcoding that would silently mis-stroke a future icon with a
        # different value instead of just using what's actually there.
        stroke_width = int(float(el.get("stroke-width", "2")))
        commands.append(serialize_path(points, path_open=(tag != "polygon"), stroke_width=stroke_width))

    body = struct.pack("<H", len(commands)) + b"".join(commands)
    header = struct.pack("<BBhh", DRAW_COMMAND_VERSION, 0, round(width), round(height))
    payload = header + body
    return b"PDCI" + struct.pack("<I", len(payload)) + payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("svg", help="Input SVG file")
    parser.add_argument("-o", "--output", required=True, help="Output .pdc file")
    args = parser.parse_args()

    data = convert(args.svg)
    with open(args.output, "wb") as f:
        f.write(data)
    print(f"{args.svg} -> {args.output} ({len(data)} bytes)")


if __name__ == "__main__":
    main()

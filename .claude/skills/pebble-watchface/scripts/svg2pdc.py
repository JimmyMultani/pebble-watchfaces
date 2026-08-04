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

Issue #41's icon (icons/25px_Steps.svg) turned out to need one more thing:
<path> support, straight-line commands only (M/L/H/V/Z -- no curves). It
also introduced a shape this script hadn't seen yet -- a fill-only closed
silhouette layered under a stroke-only detail path -- which is why elements
are now required to carry an explicit stroke (has_stroke) before being
converted at all. Emitting the fill-only path too would have been
pointless: retinting sets fill and stroke to the same runtime color (see
retint_icons() in main.c), so a solid same-colored fill sitting under the
detail path's interior lines would swallow them. Checking the stroke
path's subpaths against the fill path's outline confirmed they already
retrace the full boundary on their own (each vertex where the outline
naturally splits into a new open subpath), so the fill path was never
needed for legibility -- just dropped.

Steps also exposed a fill-color bug that #40's weather icons never
triggered: every command used to get FILL_COLOR_PLACEHOLDER regardless of
open/closed. Harmless for weather, since every one of its open commands
was a plain 2-point <line> -- Pebble fills an open path by implicitly
closing it back to its start point, and a 2-point path's implicit closure
just retraces the same line (zero area). Steps' source path splits into
several open subpaths with 4-8 points each (an artifact of how it was
authored, not a design choice), so those implicit closures became real
filled wedges -- ones that happened to tile into something that read as a
plausible solid silhouette with tread-mark cutouts, but was really just
gaps where adjacent wedges didn't quite meet. Confirmed by decoding a real
published watchface's own icon (freakified/TimeStylePebble,
resources/data/HEALTH_STEPS.pdc): its single closed silhouette command
uses fill_color=0xff, and its open interior-detail commands use
fill_color=0x00 (clear) specifically so they DON'T get an implicit-closure
fill. Fixed the same way here: closed paths keep the opaque fill
placeholder, open paths get a clear one -- see FILL_COLOR_CLEAR and
serialize_path. retint_pdc_command (main.c) has to cooperate by leaving an
already-clear fill alone rather than stomping it back to the theme color
on every retint.

Steps ultimately shipped from a different source than the one described
above, though: icons/25px_Steps.svg's shoe silhouette read fine as pure
line art, but pebbleos/Pebble_25x25_Activity.svg's trend-graph glyph
looked better once actually compared side by side in the emulator. Its
outer boundary (unlike Steps') is one real closed <polygon> with both
fill and stroke -- exactly the shape the fill-color fix above was written
to render *correctly* (solid, matching HEALTH_STEPS.pdc's own closed
command), but "correct" here still wasn't the wanted look: a large solid
same-colored silhouette swallows its own outline and every interior
accent line, the same swallowing problem the fix above solved for
Steps' open subpaths, just for a closed one this time. --hollow (see
main()) is the general escape hatch: force every command's fill clear
regardless of open/closed, for icons where "outline everything" beats
"fill what's technically fillable."
"""

import argparse
import math
import re
import struct
import xml.etree.ElementTree as ET

XMLNS = "{http://www.w3.org/2000/svg}"

DRAW_COMMAND_VERSION = 1
DRAW_COMMAND_TYPE_PRECISE_PATH = 3

FILL_COLOR_PLACEHOLDER = 0xC0  # full-alpha black; overwritten at runtime
FILL_COLOR_CLEAR = 0x00  # fully transparent; skipped by retint_pdc_command, not overwritten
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


PATH_TOKEN_RE = re.compile(r"[MLHVZ]|-?\d+\.?\d*")


def parse_path_subpaths(d):
    """Split a <path> d attribute into subpaths of (x, y) points.

    Only M/L/H/V/Z (absolute, straight-line) commands are supported --
    enough for icons/25px_Steps.svg (see module docstring). A subpath ends
    at the next M or the end of the string; Z closes it back to its first
    point. Degenerate subpaths (Illustrator sometimes exports zero-length
    M-only leftovers, e.g. Pebble_25x25_Activity.svg) collapse to fewer
    than 2 points and are dropped by the caller rather than here, since
    "valid subpath" is a property the caller (which knows whether it's
    about to emit a draw command) should decide, not this parser.
    """
    tokens = PATH_TOKEN_RE.findall(d)
    subpaths = []
    current = []
    cmd = None
    cx = cy = 0.0
    i = 0
    while i < len(tokens):
        t = tokens[i]
        if t in ("M", "L", "H", "V", "Z"):
            cmd = t
            i += 1
            if cmd == "Z":
                if current:
                    current.append(current[0])
                continue
        if cmd == "M":
            cx, cy = float(tokens[i]), float(tokens[i + 1])
            i += 2
            if current:
                subpaths.append(current)
            current = [(cx, cy)]
            cmd = "L"  # subsequent bare coordinate pairs are implicit lineto
        elif cmd == "L":
            cx, cy = float(tokens[i]), float(tokens[i + 1])
            i += 2
            current.append((cx, cy))
        elif cmd == "H":
            cx = float(tokens[i])
            i += 1
            current.append((cx, cy))
        elif cmd == "V":
            cy = float(tokens[i])
            i += 1
            current.append((cx, cy))
        else:
            raise ValueError(f"Unsupported path command in: {d}")
    if current:
        subpaths.append(current)
    return subpaths


def has_stroke(el):
    # icons/25px_Steps.svg layers a fill-only closed silhouette under a
    # stroke-only detail path (see module docstring) -- only the latter is
    # meant to become a draw command, so require an explicit, non-"none"
    # stroke rather than converting every shape tag unconditionally.
    stroke = el.get("stroke")
    return stroke is not None and stroke.lower() != "none"


def serialize_path(points, path_open, stroke_width, hollow=False):
    # Only a closed path has a real fill region -- filling an open path
    # means Pebble implicitly closes it back to its start point first, so
    # a multi-point open path (more than a straight there-and-back 2-point
    # line) would get a filled wedge that isn't in the source art. Clear
    # fill for open paths, matching freakified/TimeStylePebble's own
    # HEALTH_STEPS.pdc (see module docstring). hollow overrides this for
    # closed paths too -- see module docstring's Activity/--hollow note.
    fill_color = FILL_COLOR_CLEAR if (path_open or hollow) else FILL_COLOR_PLACEHOLDER
    body = struct.pack(
        "<BBBBBBB",
        DRAW_COMMAND_TYPE_PRECISE_PATH,
        0,  # flags
        STROKE_COLOR_PLACEHOLDER,
        stroke_width,
        fill_color,
        1 if path_open else 0,
        0,  # unused byte in path command
    )
    body += struct.pack("<H", len(points))
    for x, y in points:
        body += struct.pack("<hh", to_precise_coord(x), to_precise_coord(y))
    return body


def convert(svg_path, hollow=False):
    root = ET.parse(svg_path).getroot()
    width, height = get_viewbox_size(root)

    commands = []
    for el in root:
        tag = el.tag[len(XMLNS):]
        if tag not in ("line", "polyline", "polygon", "path"):
            continue
        if el.get("display") == "none":
            continue
        if not has_stroke(el):
            continue
        # Read directly from the SVG rather than assuming a fixed width --
        # every pebble-dev/iconography weather icon happens to use "2", but
        # hardcoding that would silently mis-stroke a future icon with a
        # different value instead of just using what's actually there.
        stroke_width = int(float(el.get("stroke-width", "2")))

        if tag == "path":
            for points in parse_path_subpaths(el.get("d", "")):
                if len(points) < 2:
                    continue  # degenerate M-only leftover, see parse_path_subpaths
                closed = points[0] == points[-1] and len(points) > 2
                for x, y in points:
                    warn_if_off_precise_grid(x, f"{tag} x")
                    warn_if_off_precise_grid(y, f"{tag} y")
                commands.append(serialize_path(points, path_open=not closed, stroke_width=stroke_width, hollow=hollow))
        else:
            points = parse_points(el)
            for x, y in points:
                warn_if_off_precise_grid(x, f"{tag} x")
                warn_if_off_precise_grid(y, f"{tag} y")
            commands.append(serialize_path(points, path_open=(tag != "polygon"), stroke_width=stroke_width, hollow=hollow))

    body = struct.pack("<H", len(commands)) + b"".join(commands)
    header = struct.pack("<BBhh", DRAW_COMMAND_VERSION, 0, round(width), round(height))
    payload = header + body
    return b"PDCI" + struct.pack("<I", len(payload)) + payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("svg", help="Input SVG file")
    parser.add_argument("-o", "--output", required=True, help="Output .pdc file")
    parser.add_argument(
        "--hollow", action="store_true",
        help="Clear the fill on closed paths too, so every command renders as outline-only "
             "(see module docstring's Activity note for when this beats the default of "
             "filling closed paths).",
    )
    args = parser.parse_args()

    data = convert(args.svg, hollow=args.hollow)
    with open(args.output, "wb") as f:
        f.write(data)
    print(f"{args.svg} -> {args.output} ({len(data)} bytes)")


if __name__ == "__main__":
    main()

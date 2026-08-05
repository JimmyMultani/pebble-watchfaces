# Third-party resources

## Weather icons (`weather-*.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`pebbleos/Pebble_25x25_*.svg`), licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Converted from SVG to Pebble Draw Command (`.pdc`) format via
`.claude/skills/pebble-watchface/scripts/svg2pdc.py`. Fill/stroke colors are
not preserved by the conversion — icons render as outline glyphs recolored at
runtime to the watchface's theme colors (closed-shape fill to the background
color, stroke to the text color, matching the source SVGs' own
`fill="#FFFFFF"`/`stroke="#000000"` convention — see `retint_icons()` in
`src/c/main.c`).

## Steps icon (`steps-icon.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`pebbleos/Pebble_25x25_Activity.svg`), licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Converted the same way as the weather icons above, with two additions to
`svg2pdc.py`: `<path>` element support (straight-line commands only), and
`--hollow`, which clears the fill on closed paths too instead of just open
ones, so this icon's outer boundary renders as an outline instead of a
solid same-colored silhouette that would otherwise swallow its own
interior detail lines (see the script's module docstring for the full
reasoning).

## Heart-rate icon (`heart-icon.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`icons/25px_Heart.svg` — a different source family than the weather/steps
icons above, still under the same repo and
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0)).

Converted the same way as the weather icons above; no `--hollow` needed
here. The source's fill-only white heart silhouette (no stroke) is dropped
by `svg2pdc.py`'s existing `has_stroke` requirement, same as it drops
Steps' fill-only layer — the remaining stroked `<path>` already splits into
a closed outline subpath and an open interior "pulse" subpath, giving the
same closed-fill/open-clear split the weather icons rely on without any
extra flag.

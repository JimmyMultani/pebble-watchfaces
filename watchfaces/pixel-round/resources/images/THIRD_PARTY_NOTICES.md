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

## Battery icons, plain (`battery-icon-*.png`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`pebbleos/battery_*_percent.png`), licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Unlike the weather/steps/heart icons above, this family has no SVG source in
the upstream repo — only tiny raster status-bar glyphs (13x7px for most
levels, 17x7px for 5% specifically, which adds a warning mark). Nearest-
neighbor upscaled and centered onto a 24x24 canvas per icon (matching
`BATTERY_ICON_SIZE`), then hard-alpha-thresholded per the bitmap gotcha in
`CLAUDE.md` — no retracing/redrawing needed, since the source pixel art is
already 1-bit.

`pixel-round` shows one of these 11 icons (5/10/20/…/100%) per battery-slot
render when not charging, picked via `battery_icon_level_index()` in
`src/c/main.c`. Retinted at runtime via `retint_bitmap_to_color()`, not the
weather/steps/heart PDC path, since these stay `GBitmap` raster resources.

## Battery icon, charging (`battery-icon-charging.png`)

Original artwork, hand-drawn pixel-by-pixel (not derived from
pebble-dev/iconography or any other third-party source) using a 25x25 grid
editor built for this purpose. Replaced an earlier attempt at 11 procedurally
-generated per-level charging icons (matching the plain set above) — that
approach repeatedly produced a broken/fragmented bolt outline at this pixel
budget, so the bolt is drawn as a single fixed icon instead, independent of
charge level (the exact percent is still shown as text alongside it, same as
every other slot). One pixel taller/wider than the plain icons'
`BATTERY_ICON_SIZE` (`BATTERY_ICON_CHARGING_SIZE`, 25 not 24) since the bolt
intentionally overhangs the battery shell above and below.

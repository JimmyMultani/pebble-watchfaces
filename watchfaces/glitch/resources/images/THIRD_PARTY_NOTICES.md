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

`weather-light-rain.pdc`'s command order was swapped from svg2pdc.py's
default document order (cloud outline, cloud detail, then its 4 drop
commands) to drops first, cloud last — same byte-level reorder technique as
`heart-icon.pdc` below (geometry unchanged, draw order only). This is what
makes the drops' data-refresh fall animation (see
`WEATHER_ICON_INDEX_LIGHT_RAIN` in `src/c/weather_anim.c`) genuinely covered by the
cloud while a drop is still tucked up inside its silhouette, rather than
rendering on top of it — Pebble draws a `GDrawCommandImage`'s command list
strictly in order, with no separate z-index to fake the layering otherwise.

`weather-heavy-rain.pdc`'s command order was swapped the same way (default
document order was cloud outline, cloud detail, then its 4 streak commands
— now streaks first, cloud last), for the same reason: its data-refresh
fall animation (see `WEATHER_ICON_INDEX_HEAVY_RAIN` in `src/c/weather_anim.c`)
needs a streak genuinely covered by the cloud while still tucked up inside
its silhouette.

`weather-light-snow.pdc`'s command order was swapped the same way (default
document order was cloud outline, cloud detail, then its 2 flakes' 4 line
commands — now the 4 flake-line commands first, cloud/detail last), for
the same reason: its data-refresh fall animation (see
`WEATHER_ICON_INDEX_LIGHT_SNOW` in `src/c/weather_anim.c`) needs each flake
genuinely covered by the cloud while still tucked up inside its
silhouette.

`weather-heavy-snow.pdc`'s command order was swapped the same way (default
document order was cloud outline, cloud detail, then its 3 flakes' 6 line
commands — now the 6 flake-line commands first, cloud/detail last), for
the same reason: its data-refresh fall animation (see
`WEATHER_ICON_INDEX_HEAVY_SNOW` in `src/c/weather_anim.c`) needs each flake
genuinely covered by the cloud while still tucked up inside its
silhouette.

`weather-generic.pdc`'s command order was swapped the same way (default
document order was sun disc, its 2 rays, cloud outline, cloud detail, then
its 3 drizzle-mark commands — now sun, rays, the 3 marks, cloud/detail
last), for the same reason: its data-refresh fall animation (see
`WEATHER_ICON_INDEX_GENERIC` in `src/c/weather_anim.c`) needs each mark genuinely
covered by the cloud while still tucked up inside its silhouette. The sun
disc and rays keep their original relative position (still before the
cloud), preserving the existing sun-partly-covered-by-cloud occlusion
described above.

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

The source SVG's own subpath order puts the open "pulse" zigzag *before*
the closed outline, which `svg2pdc.py` preserves as document order (see the
weather-generic occlusion note above) — but for this icon that ordering is
wrong: the outline's fill (retinted to the background color, so the heart
reads as hollow) draws second and paints directly over the pulse stroke
underneath it, leaving it invisible. Fixed by swapping the two commands'
byte order directly in the generated `.pdc` (geometry unchanged, draw order
only), so the outline+fill draws first and the pulse stroke draws on top of
it, matching a real heartbeat monitor's own reading rather than svg2pdc.py's
default document-order behavior. At runtime, `draw_icon_in_rect` (see
`src/c/main.c`) also toggles that stroke's color between the theme color and
`GColorClear` every draw, so it's only actually visible while the heart-rate
pulse animation is running, not as a permanent part of the icon at rest.

## Battery icons (`battery-icon-*.png`)

Original artwork, hand-drawn pixel-by-pixel (not derived from
pebble-dev/iconography or any other third-party source) using a 25x25 grid
editor built for this purpose. Two earlier attempts were tried and dropped
first: an 11-level plain set converted from pebble-dev/iconography's tiny
status-bar glyphs, and a procedurally-generated charging bolt (inset-polygon
and erode-and-subtract constructions) that repeatedly produced a broken or
illegibly thin outline at this pixel budget. Hand-drawing both the shell and
the bolt directly was more reliable than either.

`Glitch` now shows one of 6 fixed icons per battery-slot render:
5 plain levels (10/25/50/75/100%, picked via `battery_icon_level_index()` in
`src/c/main.c` — 10% doubles as "low battery", reading as a hollow rectangle
rather than a proportional sliver) plus one charging icon, independent of
charge level (the exact percent is always shown as text alongside the icon,
same as every other slot). All 6 share one 25x25 shell shape — the plain
icons' shell (border weight, corner taper, right-side nub) was traced
directly from the hand-drawn charging icon's own battery body, with the
gap where the bolt passes through the border bridged closed, so the whole
family reads as one consistent design rather than two mismatched ones.
Retinted at runtime via `retint_bitmap_to_color()`, not the weather/steps/
heart PDC path, since these stay `GBitmap` raster resources.

## Sunrise/sunset icons (`sunrise-icon.pdc`, `sunset-icon.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`pebbleos/Pebble_25x25_Sunrise.svg` and `pebbleos/Pebble_25x25_Sunset.svg`),
licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Converted the same way as the weather icons above, with no changes.

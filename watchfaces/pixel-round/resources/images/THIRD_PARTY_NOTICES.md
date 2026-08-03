# Third-party resources

## Weather icons (`weather-*.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`pebbleos/Pebble_25x25_*.svg`), licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Converted from SVG to Pebble Draw Command (`.pdc`) format via
`.claude/skills/pebble-watchface/scripts/svg2pdc.py`. Fill/stroke colors are
not preserved by the conversion — icons render as outline glyphs recolored at
runtime to the watchface's theme text color (see `retint_icons()` in
`src/c/main.c`).

## Steps icon (`steps-icon.pdc`)

Derived from [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
(`icons/25px_Steps.svg`), licensed under the
[Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0).

Converted the same way as the weather icons above, with one addition:
`svg2pdc.py` now also supports `<path>` elements (straight-line commands
only). Only the source SVG's stroke-only detail path was converted — its
separate fill-only silhouette path was dropped as redundant (see the
script's module docstring for why).

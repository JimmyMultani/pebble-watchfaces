# pixel-round

A classic Pebble C SDK watchface — `main.c` + `Window`/`Layer`, built with
the vendored `.claude/skills/pebble-watchface` skill's conventions. Migrated
off an earlier Alloy/Moddable implementation (see git history) after
Alloy's mod-injection build proved unable to link native code, which is
needed for real step/heart-rate/battery data (`health_service_*`,
`battery_state_service_*`).

## Building & running

Dependencies are managed via the repo's root Yarn workspace — run
`yarn install` from the repo root, not this directory.

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --emulator gabbro      # install on the gabbro emulator
pebble install --phone <ip>           # install to a paired phone
```

## Target platforms

**emery** (Pebble Time 2, rectangular) and **gabbro** (Pebble Round 2,
round). Other platforms are currently not supported.

## Design

A 4-slot cross around the central time block: **top** (date) and **right**
(weather) are fixed; **left** and **bottom** are user-configurable,
independently assignable to heart rate, steps, battery, or hidden entirely
(see Settings below). Left mirrors weather's narrow icon-above-value
corner-bracket treatment; bottom is a wide icon-beside-value row — a
viewfinder-style frame rather than a rounded chip, matching the sharp,
blocky pixel-art language of the font and icons.

Rendering is one full-bounds `Layer` with a single `canvas_update_proc`
calling per-module draw functions (`draw_date`, `draw_time`,
`draw_weather_badge`, `draw_left_slot`, `draw_bottom_slot`) — see
`src/c/main.c`. `draw_left_slot`/`draw_bottom_slot` resolve the configured
`SlotType` via `get_slot_content` and delegate to the shared
`draw_narrow_badge`/`draw_wide_row` layout helpers, so heart rate, steps,
and battery all share one rendering path per slot shape rather than each
having a bespoke draw function. This mirrors the pre-migration Alloy
compositor's `module.draw(renderer, ctx)` shape and the vendored skill's
own `templates/static-watchface.c` pattern, rather than composing many
separate `TextLayer`/`BitmapLayer` instances.

Visitor TT1 has real metrics quirks at large point sizes (documented in the
top-level `CLAUDE.md`) — the `TIME_ROW1_TOP`/`TIME_ROW2_TOP`/`DATE_ROW_TOP`
constants at the top of `main.c` are empirically calibrated via a
screenshot pixel-scan, not derived analytically. Re-measure them (fresh
`pebble kill && pebble wipe && pebble install` + `pebble screenshot`,
compare against a Pillow row/column-scan) if the font, row height, or row
count changes.

The left/bottom slots and the weather badge use a dedicated smaller font
(`FONT_VISITOR_TT1_18`, `s_badge_font`) for their values — on `emery`
(rectangular, narrower than `gabbro`'s inscribed-circle safe area) a
4-5 character value at 24px is wide enough to visually overlap the time
digits. 18px was chosen (bumped up from the original 14px) as one of the
few sizes with no FreeType mono-hinting advance-width inflation (see
"Digits and letters" below) and was stress-tested on `emery` with the
widest realistic values in every slot at once (`"100"` battery left,
`"100"` battery bottom, `"-15°C"` weather right) with clean margins. See
the `CLAUDE.md` gotcha on this if extending any slot's content further.

## Digits and letters: solid grid

`VisitorTT1.ttf`'s ten digit glyphs (`zero`–`nine`) and all 26 uppercase
letters (`A`–`Z`) are redrawn as a solid grid — 5 columns by 7 rows for
digits and most letters, 7 columns by 7 rows for `M`/`W` to fit their
zigzag — each "on" cell a full square filling its cell edge-to-edge, so
adjacent "on" cells merge into one connected shape. The zero includes the
classic dot-matrix-style slashed zero (a stepped diagonal band through the
counter), and every digit/letter shape was hand-matched against a reference
image (see git history on this file's `resources/fonts/VisitorTT1.ttf` and
the `fontTools` patch approach below) since guessing exact shapes from an
image took several rounds to get right. The stock `space` glyph's advance
width was also rescaled (600 → 420 units) to match the new letters' tighter
box — left at its original width, a word gap (e.g. the date row's `"JUL
30"`) read visibly oversized next to the new glyphs.

The intended spacing convention is exactly **1 grid cell** between adjacent
characters (a character `N` cells wide gets an advance of `N + 1` cells).
Pebble's font pipeline rasterizes with FreeType's monochrome hinting target,
which inflated this to roughly 4x too wide at 32px/24px specifically (14px
and 112px were unaffected) — a FreeType autohint quirk reacting to this
font's uniform synthetic stem widths, not a font-file bug. Fixed with a
per-resource `"trackingAdjust"` in `package.json` (`-6` at 32px, `-4` at
24px) rather than touching the glyphs themselves. See the `CLAUDE.md`
gotcha for the full measurement methodology if this needs revisiting.

Some letters (`K`, `M`, `Q`, `V`, `W`, `X`, `Z`) have diagonal strokes built
from cells that only touch corner-to-corner, not edge-to-edge — visually
similar to the isolated-dot failure mode below. Confirmed via an on-device
14px screenshot (the smallest size used) that these render cleanly with no
checkerboard artifacts: corner-touching cells still share a vertex, unlike
the fully-gapped dots/`%`-glyph case, which had no touching neighbor at
all.

An earlier attempt used a true dot-matrix look instead — small separated
dot/circle shapes with a visible gap, one per grid cell — which looked
right at the 112px time size but rasterized into a broken checkerboard at
smaller sizes (32px date, 14px badges): each dot is only 1-3 physical
pixels there, almost entirely "edge" with no solid interior for Pebble's
renderer to anti-alias cleanly. The current solid-fill design avoids this
entirely and works at every size actually used, with no separate font file
needed. This same failure mode turned out to be a **pre-existing** bug in
this font's stock `%` glyph (two tiny circular "holes"), confirmed to
break at every size actually tested — the battery value drops the `%`
suffix rather than trying to fix that glyph. See the `CLAUDE.md` gotchas
for the full account, including two easy-to-miss follow-on mistakes (cells
must be perfectly square, and each patched glyph's advance width needs
updating to match its new outline width — see the same `fontTools` patch
script pattern for both).

## Settings

This watchface has a phone-side settings webview built with
[Clay](https://github.com/pebble-dev/clay): a **Left slot** and **Bottom
slot** dropdown (each: None / Heart rate / Steps / Battery — defaults
Heart rate / Battery, matching the reference layout), plus weather
visibility/Fahrenheit toggles. See the repo's
[docs/clay-config.md](../../docs/clay-config.md) for how this is wired up,
and the note below on `select` fields specifically.

## Complications: heart rate, steps, battery

All three read directly from watch-side services — no phone-side code, and
each can be assigned to either the left (narrow badge) or bottom (wide row)
slot via settings:

- **Heart rate**: `health_service_peek_current_value(HealthMetricHeartRateBPM)`,
  gated by `health_service_metric_accessible()`. Requires the `"health"`
  capability (already declared).
- **Steps**: `health_service_sum_today(HealthMetricStepCount)`, same
  accessibility gate. Falls back to `"--"` if data isn't available.
- **Battery**: `battery_state_service_peek()`/`_subscribe()` — no
  accessibility gate, no capability needed. Charging state is shown by
  swapping in a second icon with a small bolt mark
  (`battery-icon-charging.png`) rather than appending to the text, so the
  value's width never grows past `"100"` (a `"+"` suffix was tried first
  and measured wide enough to overlap the time digits on `emery`). Shown
  as a bare number, no `%` — the font's stock `%` glyph has a rendering bug
  at every size tested (see "Digits" above).

Both heart rate and step-count emulator injection
(`emu-heart-rate`/`emu-steps`) are confirmed non-functional in this
SDK/`pebble-tool` combination — `health_service_metric_accessible()`
reports `Available` but the peeked/summed value never reflects the
injected reading (for heart rate this means the emulator shows a literal
`0` BPM, not the `"--"` placeholder, since accessibility reports available
but there's no real sensor). See the `CLAUDE.md` gotcha; unaffected by
real hardware.

**`select` settings gotcha:** unlike `slider`/numeric `input` fields,
`@rebble/clay`'s `select` type always sends its value as a plain string
(confirmed in `node_modules/@rebble/clay/README.md`), never coerced to a
number. `inbox_received_callback` reads `leftSlotType`/`bottomSlotType` via
`tuple->value->cstring` + `atoi()`, not `->value->int32`.

## Weather

Fetched entirely on the phone side (`src/pkjs/weather.js` — geolocation +
Open-Meteo + WMO-code-to-icon mapping) and pushed to the watch as two small
integers over AppMessage; see [docs/networking.md](../../docs/networking.md).

## Project layout

```
src/c/main.c                   Watch-side C: canvas rendering, AppMessage, settings
src/pkjs/index.js              PebbleKit JS (phone-side) entry point
src/pkjs/config.js             Clay settings schema (phone-side config webview)
src/pkjs/weather.js            Phone-side weather fetch + icon mapping
resources/fonts/VisitorTT1.ttf Custom pixel font (time/date/badges text), digits redrawn as solid 5x7 grid
resources/images/weather-icons.png  8-cell weather icon sprite strip
resources/images/steps-icon.png     Steps complication footprint icon
resources/images/battery-icon.png   Battery complication icon
resources/images/battery-icon-charging.png  Battery complication icon (charging state)
resources/images/heart-icon.png     Heart rate complication icon
package.json                   Project metadata (UUID, platforms, resources, messageKeys)
wscript                        Build rules — usually no need to edit
```

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>. See also the
repo root's `.claude/skills/pebble-watchface/` skill and
`tutorials/c-watchface-tutorial/` for the reference patterns this watchface
follows.

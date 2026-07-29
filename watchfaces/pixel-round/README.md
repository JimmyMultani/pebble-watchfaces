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
(`FONT_VISITOR_TT1_14`, `s_badge_font`) for their values — on `emery`
(rectangular, narrower than `gabbro`'s inscribed-circle safe area) a
4-5 character value at 24px is wide enough to visually overlap the time
digits, and separately the `%` glyph's small dot features alias badly at
24px (see "Digits" below). See the `CLAUDE.md` gotcha on this if extending
any slot's content.

## Digits: dot-matrix time, solid elsewhere

The time font (`FONT_VISITOR_TT1_112`) loads from a separate file,
`resources/fonts/VisitorTT1Dots.ttf` — a copy of `VisitorTT1.ttf` with only
the digit glyphs (`zero`–`nine`) replaced by a true 5×7 dot-matrix pattern
(each "on" cell an octagon standing in for a circular LED dot), including
the classic dot-matrix slashed zero. Every other font resource
(`_32`/`_24`/`_14`) still loads the original `VisitorTT1.ttf` with its
normal solid-segment digits.

This split exists because the dot-matrix vector shapes only rasterize
cleanly at large sizes. Each dot is an isolated small shape, so at 112px it
has enough physical pixels for a solid interior with clean anti-aliased
edges — but at 32px/14px each dot shrinks to only 1-3px, almost entirely
"edge," and Pebble's font renderer dithers that into a visibly broken
checkerboard rather than a legible digit (confirmed via on-device
screenshots, not just the Pillow preview render — Pillow's own antialiasing
looked merely "soft" at 14px, not broken, so it undersold the real
on-device severity). The pre-existing `%` glyph's two tiny dot-shaped
"holes" hit the same failure mode at 24px, which is what first surfaced
this — see the `CLAUDE.md` gotcha for the full account. If either digit
size ever needs its own dot-matrix treatment, budget for a proportionally
denser dot/gap ratio at that size (or a bitmap-font fallback) rather than
reusing the 112px glyph shapes as-is.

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
  value's width never grows past `"100%"` (a `"+"` suffix was tried first
  and measured wide enough to overlap the time digits on `emery`).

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
resources/fonts/VisitorTT1.ttf     Custom pixel font (date/badges/steps text)
resources/fonts/VisitorTT1Dots.ttf Same font, digits replaced with 5x7 dot-matrix (time only)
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

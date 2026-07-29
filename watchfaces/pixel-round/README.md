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

Four complication positions surround the central time block: **top**
(date) and **bottom** (steps) are full-width text rows; **left** (battery)
and **right** (weather) are narrow verticals, each an icon above a value,
framed by short corner-bracket marks — a viewfinder-style frame rather than
a rounded chip, matching the sharp, blocky pixel-art language of the font
and icons.

Rendering is one full-bounds `Layer` with a single `canvas_update_proc`
calling per-module draw functions (`draw_date`, `draw_time`,
`draw_weather_badge`, `draw_battery_badge`, `draw_steps_row`) — see
`src/c/main.c`. The two narrow-slot badges share their corner-bracket
layout geometry via `draw_narrow_badge`. This mirrors
the pre-migration Alloy compositor's `module.draw(renderer, ctx)` shape and
the vendored skill's own `templates/static-watchface.c` pattern, rather
than composing many separate `TextLayer`/`BitmapLayer` instances.

Visitor TT1 has real metrics quirks at large point sizes (documented in the
top-level `CLAUDE.md`) — the `TIME_ROW1_TOP`/`TIME_ROW2_TOP`/`DATE_ROW_TOP`
constants at the top of `main.c` are empirically calibrated via a
screenshot pixel-scan, not derived analytically. Re-measure them (fresh
`pebble kill && pebble wipe && pebble install` + `pebble screenshot`,
compare against a Pillow row/column-scan) if the font, row height, or row
count changes.

The two narrow badges use a dedicated smaller font (`FONT_VISITOR_TT1_14`,
`s_badge_font`) rather than the 24px font used elsewhere — on `emery`
(rectangular, narrower than `gabbro`'s inscribed-circle safe area) a
4-5 character value at 24px is wide enough to visually overlap the time
digits. See the `CLAUDE.md` gotcha on this if extending either badge's
content.

## Settings

This watchface has a phone-side settings webview built with
[Clay](https://github.com/pebble-dev/clay), covering the steps row's
visibility, heart rate (settings-only, no visual slot), battery visibility,
and weather visibility/Fahrenheit toggles. See the repo's
[docs/clay-config.md](../../docs/clay-config.md) for how this is wired up.

## Steps

The steps row shows today's step count straight from the watch's own
`health_service_sum_today(HealthMetricStepCount)` — no phone-side code
needed, since the classic C SDK can call `health_service_*` directly (unlike
the pre-migration Alloy build, see issue #4). Falls back to a "-- steps"
placeholder if `health_service_metric_accessible()` reports the data isn't
available (no permission granted, or unsupported). Requires the `"health"`
capability in `package.json`.

## Battery

The left badge reads `battery_state_service_peek()`/`_subscribe()` directly
— no phone-side code, no capability declaration needed (unlike `"health"`).
Shows the charge percentage; charging state is shown by swapping in a
second icon with a small bolt mark (`battery-icon-charging.png`) rather
than appending to the text, so the value's width never grows past `"100%"`
(a `"+"` suffix was tried first and measured wide enough to overlap the
time digits on `emery`).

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
resources/fonts/VisitorTT1.ttf Custom pixel font (time/date/weather/steps text)
resources/images/weather-icons.png  8-cell weather icon sprite strip
resources/images/steps-icon.png     Steps row footprint icon
resources/images/battery-icon.png   Battery badge icon
resources/images/battery-icon-charging.png  Battery badge icon (charging state)
package.json                   Project metadata (UUID, platforms, resources, messageKeys)
wscript                        Build rules — usually no need to edit
```

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>. See also the
repo root's `.claude/skills/pebble-watchface/` skill and
`tutorials/c-watchface-tutorial/` for the reference patterns this watchface
follows.

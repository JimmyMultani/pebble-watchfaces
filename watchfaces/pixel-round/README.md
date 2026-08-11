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

## Releases

Releases (GitHub Release + Pebble App Store publish) are automated per the
repo root's [README.md § Releasing](../../README.md#releasing) — driven by
Conventional Commits under this directory, via `release-please`.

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

The `TIME_ROW1_TOP`/`TIME_ROW2_TOP`/`DATE_ROW_TOP` constants at the top of
`main.c` are direct stacking math (date height + gap + time height), not
empirical fudge factors — see "PixelRound.ttf" below for why that's
possible now. They're still per-platform and still worth re-measuring via
a screenshot pixel-scan if the font, row height, or row count changes;
gabbro in particular is a real 260×260 display (`PBL_DISPLAY_WIDTH`/
`_HEIGHT` in the SDK's platform config), not the 180×180 a Pebble Round's
name might suggest — check `pebble_sdk_platform.pebble_platforms` rather
than assuming.

The left/bottom slots and the weather badge share a dedicated smaller font
(`FONT_PIXEL_ROUND_14`, `s_badge_font`) for their values — on `emery`
(rectangular, narrower than `gabbro`'s inscribed-circle safe area) a
4-5 character value at a too-large size is wide enough to visually overlap
the time digits; 14px is stress-tested clean with the widest realistic
value in every slot at once (`"100"` battery left, `"88888"` steps bottom,
`"-15F"` weather right). See the `CLAUDE.md` gotcha if extending any
slot's content further, and the note below on `graphics_draw_text` silently
dropping a long string's leading character.

## PixelRound.ttf: a purpose-built font, not a patched stock one

Earlier iterations patched individual glyphs into a stock font
(`VisitorTT1.ttf`, 227 glyphs, 32.5KB) inherited from the pre-migration
Alloy version. Once every glyph actually used in this app (`A`–`Z`,
`0`–`9`, space, `-` — 38 total) had been redrawn or was a deliberate fresh
design, there was no reason to keep dragging along the other ~188 unused
stock glyphs (accented Latin, punctuation, ligatures) — they were still
contributing to the compiled resource size (`glyf` + `hdmx`, which scale
with total glyph count, were 87% of the file) for characters this
watchface never draws. `PixelRound.ttf` (built from scratch by
`scripts/build_font.py` via `fontTools.fontBuilder.FontBuilder` — run it
directly to regenerate the font) contains exactly those 38 glyphs plus the
mandatory `.notdef`, at **8.4KB**.

Every digit and letter is a solid grid — 5 columns by 7 rows for most
glyphs, 7 columns by 7 rows for `M`/`W` to fit their zigzag — each "on"
cell a full square filling its cell edge-to-edge, so adjacent "on" cells
merge into one connected shape. `-` is a simple new design in the same
style (a short middle bar). The zero keeps the classic dot-matrix-style
slashed zero (a stepped diagonal band through the counter).

**There's no `°` (degree) glyph, deliberately.** `graphics_draw_text`
silently drops the *leading* character of any string containing it in a
narrow badge box — confirmed by extensive A/B testing (box
width/position/alignment, forcing the glyph's bounding box to match every
other glyph's) that all failed to fix it, while an identical-length
ASCII-only string in the exact same box rendered correctly every time. The
weather badge shows a bare number for Celsius (already the implicit
default) and a number + `F` for Fahrenheit — same treatment as the
battery value's dropped `%`, working around the display rather than the
underlying rendering bug. See the `CLAUDE.md` gotcha for the full
elimination process if this ever needs revisiting.

**`unitsPerEm` is `490` (`= 7 cells × 70 units`), and the 7-row grid fills
the entire em** — glyph ink runs from `y=0` to `y=490` with zero reserved
headroom above or below. This means `pixelHeight` in a `package.json` font
resource entry now equals the *actual rendered glyph height in pixels*,
exactly — e.g. `pixelHeight: 56` really is a 56px-tall glyph. The old
`VisitorTT1.ttf`-based font only filled about half its `1000`-unit em
(a `490`-unit-tall glyph design left over from an earlier iteration,
carried through unchanged), so `pixelHeight: 112` actually rendered at
~55px — a confusing, indirect relationship that this rebuild removes.
Only `unitsPerEm` being a multiple of 7 makes this land on whole pixels
consistently; see the `CLAUDE.md` gotcha for the algebra if this ratio
ever needs to change.

**Every `pixelHeight` used in this app's resources is a multiple of 7**
(`14`, `56`) so each grid cell lands on an exact integer number of physical
pixels (`70/490 × pixelHeight`, i.e. `pixelHeight / 7`). This isn't just
tidiness: a non-multiple (`16` was tried for the date row) can round two
*adjacent* "on" cells' shared edge to different pixel boundaries — each
cell is its own independent rectangle contour in the font, not merged into
one polygon — producing a visible 1px gap splitting what should be one
solid connected stroke (caught on the date row's `1`, whose 3-cell-wide
flag rendered as `####` + a stray gap + `##`). Confirmed via `freetype-py`
that `14`/`56` are also clean sizes with no FreeType mono-hinting
advance-width anomaly (a separate, size-specific FreeType autohint quirk
this font is prone to — see `CLAUDE.md`).

**`graphics_draw_text` renders ink starting at *exactly* the `GRect`'s top
edge** with this font (a direct consequence of `ascent == pixelHeight`,
`descent == 0` — there's no reserved margin for the renderer to center
text within). This is a real behavior change from the old font (which had
unused headroom that accidentally provided vertical margin) and affects
every hardcoded Y position in `main.c`, not just the row-top constants:
`draw_wide_row`'s icon+text pairing needed an explicit
`row_top + (icon_size - text_size.h) / 2` to keep the value vertically
centered against its icon, where the old font's implicit centering used to
paper over the same math being absent.

**`graphics_text_layout_get_content_size` understates the width actually
needed to render a 5+ character value with this font.** A `GRect` sized to
exactly the measured width (plus a couple of px) drops the string's
leading character; padded generously wider (confirmed working: measured
width + 40px, split evenly on both sides), all characters render. Both
`draw_narrow_badge` and `draw_wide_row` use generous fixed padding rather
than the tight measured value for this reason — not (only) a visual
choice.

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
  as a bare number, no `%` — the battery icon already makes the value's
  meaning clear, and `PixelRound.ttf` doesn't include a `%` glyph at all
  (the original stock font's `%` had a checkerboard rendering bug at every
  size tested, one of the reasons this app moved off it entirely).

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
resources/fonts/PixelRound.ttf  Custom pixel font (time/date/badges text), built from scratch — see scripts/build_font.py
scripts/build_font.py          Regenerates PixelRound.ttf from its glyph patterns
resources/images/weather-icons.png  8-cell weather icon sprite strip
resources/images/steps-icon.png     Steps complication footprint icon
resources/images/battery-icon.png   Battery complication icon
resources/images/battery-icon-charging.png  Battery complication icon (charging state)
resources/images/heart-icon.png     Heart rate complication icon
resources/images/THIRD_PARTY_NOTICES.md  Per-icon provenance/license notes
package.json                   Project metadata (UUID, platforms, resources, messageKeys)
wscript                        Build rules — usually no need to edit
```

## Credits

**Design inspiration:** the overall look — dot-matrix digits, corner-bracket
complication badges — is inspired by [m8face](https://play.google.com/store/apps/details?id=dev.rdnt.m8face)
by rdnt.

**Icons:** the weather, steps, and heart-rate icons are converted from
[pebble-dev/iconography](https://github.com/pebble-dev/iconography) SVGs
(Apache License 2.0); the battery icons are original hand-drawn artwork. See
[resources/images/THIRD_PARTY_NOTICES.md](resources/images/THIRD_PARTY_NOTICES.md)
for the full per-icon breakdown.

**Font:** `PixelRound.ttf` is an original font built from scratch for this
watchface — see "PixelRound.ttf: a purpose-built font, not a patched stock
one" above.

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>. See also the
repo root's `.claude/skills/pebble-watchface/` skill and
`tutorials/c-watchface-tutorial/` for the reference patterns this watchface
follows.

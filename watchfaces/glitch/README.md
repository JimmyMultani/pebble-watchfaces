# Glitch

A pixel-art watchface for Pebble with blocky, solid-grid digits and
corner-bracket complications for weather, heart rate, steps, and battery.

## Features

- **Blocky pixel-grid time and date** in a custom pixel font, with a brief
  "glitch" jitter animation on the digits every time the minute (or hour)
  changes.
- **Four complication slots** — top, bottom, left, and right around the
  time — each independently set to Date, Weather, Feels like,
  Sunrise/sunset, High/low, Heart rate, Steps, Battery, or hidden
  entirely.
- **Live weather**, fetched via your phone's location — shows a
  condition icon (sunny, partly cloudy, cloudy, rain, snow, or generic)
  plus the current temperature, in Celsius or Fahrenheit. Icons play a
  small animation whenever the forecast condition changes. A separate
  Feels like complication shows the apparent temperature with a
  thermometer icon, Sunrise/sunset shows whichever comes next, and
  High/low shows today's forecast range.
- **Heart rate and step count**, read straight from the watch's own
  health sensors. The heart icon gives a quick pulse animation whenever
  your heart rate reading changes.
- **Battery level**, shown as both an icon (which fills in with charge
  level) and a percentage, with a distinct icon while charging.
- **12- or 24-hour time.**
- **Light and dark theme presets**, or pick your own background, text,
  and accent colors.
- **Animations can be turned off** entirely for a fully static face.
- **Animations pause while you sleep** to save battery (can be turned off).

## Compatibility

Built for **Pebble Time 2 (emery)** and **Pebble Round 2 (gabbro)**. Other
Pebble models are not currently supported.

## Installation

Install Glitch from the Pebble appstore, or build it from source and
sideload the resulting `.pbw` — see the repo root [README.md](../../README.md)
for build instructions.

## Settings

Configure Glitch from its settings page in the Pebble app (or the
emulator's config webview):

- **Complications** — one dropdown per slot (top/bottom/left/right):
  None, Heart rate, Steps, Battery, Date, Weather, Feels like,
  Sunrise/sunset, or High/low.
  Assigning a complication to a new slot automatically clears it from
  wherever it was before, so the same complication never shows twice at
  once.
- **Time** — toggle between 12-hour and 24-hour display.
- **Appearance** — pick the Dark or Light theme preset, or set your own
  background, text, and accent colors individually.
- **Animations** — turn all animations (digit glitch, heart pulse,
  weather icon transitions) on or off, and choose whether they pause while
  your watch detects you're asleep (on by default).
- **Weather** — toggle between Celsius and Fahrenheit.

## Weather

Weather is fetched on your phone using its location and
[Open-Meteo](https://open-meteo.com/), then sent to the watch — no
account or API key required.

## Credits

**Design:** the overall look — blocky pixel-grid digits, corner-bracket
complication badges — and the digit shapes are modeled on the published
screenshots of
[M8](https://github.com/rdnt/m8) by Tasos Papalyras
([rdnt](https://github.com/rdnt)), a Wear OS watch face released under the
[MIT License](https://github.com/rdnt/m8/blob/main/LICENSE) (also on
[Google Play](https://play.google.com/store/apps/details?id=dev.rdnt.m8face)).
No M8 source code, font files, or other assets were used.

**Icons:** the weather, sunrise/sunset, steps, and heart-rate icons are
converted from
[pebble-dev/iconography](https://github.com/pebble-dev/iconography) SVGs
(Apache License 2.0); the battery, feels-like thermometer, and high/low icons are
original hand-drawn artwork.
See
[resources/images/THIRD_PARTY_NOTICES.md](resources/images/THIRD_PARTY_NOTICES.md)
for the full per-icon breakdown.

**Font:** the pixel font used for the time, date, and complication values
is built from scratch for this watchface. Its 0-9 digit shapes were drawn
to match M8's look from its screenshots; the letters and hyphen are
original designs. See
[resources/fonts/THIRD_PARTY_NOTICES.md](resources/fonts/THIRD_PARTY_NOTICES.md)
for M8's license notice.

## For developers

This is a classic Pebble C SDK watchface (`main.c` + `Window`/`Layer`).
For build/install commands, release process, and implementation notes
(font pipeline, layout math, emulator quirks), see the repo root
[README.md](../../README.md) and [CLAUDE.md](../../CLAUDE.md), plus the
detailed write-ups under [docs/gotchas/](../../docs/gotchas/).

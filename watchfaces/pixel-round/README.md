# pixel-round

A classic Pebble C SDK watchface — `main.c` + `Window`/`Layer`, built with
the vendored `.claude/skills/pebble-watchface` skill's conventions. Migrated
off an earlier Alloy/Moddable implementation (see git history) after
Alloy's mod-injection build proved unable to link native code, which is
needed for real step/heart-rate data (`health_service_*`).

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

## Settings

This watchface has a phone-side settings webview built with
[Clay](https://github.com/pebble-dev/clay), covering step/heart-rate
visibility toggles (currently inert — no real data source yet, see issue
#2) and weather visibility/Fahrenheit toggles. See the repo's
[docs/clay-config.md](../../docs/clay-config.md) for how this is wired up.

## Weather

Fetched entirely on the phone side (`src/pkjs/weather.js` — geolocation +
Open-Meteo + WMO-code-to-icon mapping) and pushed to the watch as two small
integers over AppMessage; see [docs/networking.md](../../docs/networking.md).

## Project layout

```
src/c/main.c                   Watch-side C: rendering, AppMessage, settings
src/pkjs/index.js              PebbleKit JS (phone-side) entry point
src/pkjs/config.js             Clay settings schema (phone-side config webview)
src/pkjs/weather.js            Phone-side weather fetch + icon mapping
resources/fonts/VisitorTT1.ttf Custom pixel font (time/date/weather text)
resources/images/weather-icons.png  8-cell weather icon sprite strip
package.json                   Project metadata (UUID, platforms, resources, messageKeys)
wscript                        Build rules — usually no need to edit
```

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>. See also the
repo root's `.claude/skills/pebble-watchface/` skill and
`tutorials/c-watchface-tutorial/` for the reference patterns this watchface
follows.

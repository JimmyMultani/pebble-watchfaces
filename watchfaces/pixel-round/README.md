# pixel-round

A Pebble Alloy project — embedded JavaScript on the watch, powered by Moddable
XS, alongside C.

## Building & running

Dependencies are managed via the repo's root Yarn workspace — run
`yarn install` from the repo root, not this directory.

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

## Target platforms

Alloy targets the modern Pebble hardware: **emery** (Pebble Time 2) and
**gabbro** (Pebble Round 2). Other platforms are currently not supported.

## Settings

This watchface has a phone-side settings webview built with
[Clay](https://github.com/pebble-dev/clay), covering step/heart-rate
visibility toggles and a block-separation slider for the pixel-grid layout.
See the repo's [docs/clay-config.md](../../docs/clay-config.md) for how this
is wired up, and the root [CLAUDE.md](../../CLAUDE.md) for SDK-specific
gotchas around settings storage on this build.

## Project layout

```
src/c/mdbl.c                   C glue around the Moddable runtime
src/embeddedjs/main.js         JavaScript that runs on the watch
src/embeddedjs/manifest.json   Moddable manifest
src/pkjs/index.js              PebbleKit JS (phone-side) code
src/pkjs/config.js             Clay settings schema (phone-side config webview)
package.json                   Project metadata (UUID, platforms, resources)
wscript                        Build rules — usually no need to edit
```

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>

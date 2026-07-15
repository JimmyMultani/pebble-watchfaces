# pebble-watchfaces

This repo uses Yarn v4 (Berry) with real Yarn workspaces — see `README.md`.

## Pebble Alloy / Moddable SDK gotchas

- On this gabbro/Alloy build, `pebble/message`'s `new Message({ keys: [...] })` crashes the whole app at native level (bypasses `try`/`catch`, hangs the emulator) if a plain JS object literal with matching property names exists anywhere in the module, _or_ if the settings store is wrapped in a closure-based factory (`get`/`update`/`onChange` pattern) around a `Map` — even with no naming collision. The only combination confirmed safe: store settings as a bare top-level `Map`, mutated directly (`.set()`) inside `onReadable`, with no wrapping factory function.
- The trigger above is specifically an in-scope identifier's name matching a `Message` `keys` entry — keep internal settings-store keys named differently than the wire `messageKey`s and `localStorage` is fine too; see [docs/clay-config.md](docs/clay-config.md).
- Adding a Clay-based settings config to a watchface (dependency, schema, message keys, pkjs/embeddedjs wiring) follows a set pattern — see [docs/clay-config.md](docs/clay-config.md).
- A watchface with a Clay config needs `"capabilities": ["configurable"]` in `package.json`'s `pebble` block or the Settings entry won't show up.
- Need `fetch()` in embeddedjs (e.g. for weather)? See [docs/networking.md](docs/networking.md) — requires `@moddable/pebbleproxy` wiring in pkjs; prefer Open-Meteo over OpenWeatherMap since it needs no API key.
- Want a real (non-hand-rolled) pixel font instead of a hand-authored glyph grid? See [docs/bitmap-fonts.md](docs/bitmap-fonts.md) for the `commodetto`/manifest-resource pattern.
- Every `pebble build`/`pebble install` shells out to `npm install`, whose bundled `@npmcli/arborist` unconditionally rewrites root `yarn.lock` into classic Yarn v1 format as a side effect — unfixed upstream as of the latest npm ([npm/cli#5126](https://github.com/npm/cli/issues/5126)). The root `.npmrc` (`save=false`) is the primary defense: it disables arborist's lockfile-save step entirely, so `npm install` never touches `package-lock.json` or `yarn.lock`. A `yarn install`-installed pre-commit hook is the backstop in case that's ever bypassed — it blocks committing a corrupted `yarn.lock`; if it fires: `rm -f package-lock.json && yarn install`.

# pebble-watchfaces

This repo uses Yarn v4 (Berry) with real Yarn workspaces — see `README.md`.

## Pebble Alloy / Moddable SDK gotchas

- On this gabbro/Alloy build, `pebble/message`'s `new Message({ keys: [...] })` crashes the whole app at native level (bypasses `try`/`catch`, hangs the emulator) if a plain JS object literal with matching property names exists anywhere in the module, _or_ if the settings store is wrapped in a closure-based factory (`get`/`update`/`onChange` pattern) around a `Map` — even with no naming collision. The only combination confirmed safe: store settings as a bare top-level `Map`, mutated directly (`.set()`) inside `onReadable`, with no wrapping factory function.
- Adding a Clay-based settings config to a watchface (dependency, schema, message keys, pkjs/embeddedjs wiring) follows a set pattern — see [docs/clay-config.md](docs/clay-config.md).

# Adding a Clay config to a watchface

Reference implementation: `watchfaces/pixel-round`.

## 1. Add the dependency

Use `@rebble/clay` (the actively maintained `pebble-dev/clay` fork), not the
original `pebble-clay` package on npm — the original predates Pebble Round 2
and doesn't ship a `gabbro` platform build. `@rebble/clay` already includes
`gabbro` (and `flint`) in its `dist.zip`, so no vendoring or patching is
needed:

```
yarn workspace <watchface-name> add @rebble/clay
```

## 2. Write the config schema

Add `config/clay-config.js` at the watchface's root, exporting an array of
Clay component definitions (`heading`, `section`, `toggle`, `input`,
`select`, `slider`, `submit`, etc.). Each input-producing item needs a
`messageKey`.

## 3. Declare the message keys

List every `messageKey` used in the config under `pebble.messageKeys` in the
watchface's `package.json`, in the same order the config defines them.

## 4. Wire up the phone-side (pkjs)

In `src/pkjs/index.js`:

```js
var Clay = require('@rebble/clay');
var clayConfig = require('../../config/clay-config');
var clay = new Clay(clayConfig);
```

Clay auto-handles the `showConfiguration`/`webviewclosed` events, so no
manual `Pebble.addEventListener` wiring is needed for the config webview
itself.

## 5. Wire up the watch-side (embeddedjs)

Receive settings via `pebble/message`'s `Message` class, and store them in a
**bare top-level `Map`**, mutated directly inside `onReadable` — see the
gotcha in the top-level `CLAUDE.md` for why this specific shape is required
on this SDK build (no closures/factories, no `localStorage`).

If a setting affects how a render module is constructed (e.g. a layout
parameter baked in at creation time, like `pixel-round`'s block-separation
slider), rebuild the affected modules inside `onReadable` after updating the
`Map`, rather than trying to mutate an already-constructed module in place.

## Watch out for: numeric type coercion

`Clay`/`AppMessage` don't guarantee a `slider` or numeric `input` value
arrives on the watch as a JS number — it can come through as a string. Cast
explicitly per key in `onReadable` (see `blockSeparationPx` in `main.js`):

```js
settings.set(key, key === 'blockSeparationPx' ? Number(value) : value);
```

Forgetting this for a new numeric setting won't error — it'll just silently
produce string concatenation or `NaN` wherever the value is used in
arithmetic, which is easy to miss in testing.

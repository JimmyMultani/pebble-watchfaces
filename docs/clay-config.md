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

Add `src/pkjs/config.js`, colocated with the rest of the phone-side code,
exporting an array of Clay component definitions (`heading`, `section`,
`toggle`, `input`, `select`, `slider`, `submit`, etc.). Each input-producing
item needs a `messageKey`.

## 3. Declare the message keys

List every `messageKey` used in the config under `pebble.messageKeys` in the
watchface's `package.json`, in the same order the config defines them.

## 4. Add the `configurable` capability

Add `"configurable"` to `pebble.capabilities` in `package.json` — without it
the Settings entry for the watchface doesn't show up.

## 5. Wire up the phone-side (pkjs)

In `src/pkjs/index.js`:

```js
var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var clay = new Clay(clayConfig);
```

Clay auto-handles the `showConfiguration`/`webviewclosed` events, so no
manual `Pebble.addEventListener` wiring is needed for the config webview
itself.

## 6. Wire up the watch-side (embeddedjs)

Receive settings via `pebble/message`'s `Message` class, and store them in a
**bare top-level `Map`**, mutated directly inside `onReadable` — see the
gotcha in the top-level `CLAUDE.md` for why this specific shape is required
on this SDK build (no wrapping closure/factory around the `Map`).

Give the `Map`'s internal keys different names than the wire `messageKey`s
(e.g. `blockSeparationPx` on the wire, `blockGapPx` internally — see
`main.js`). The native crash this SDK build is prone to (see the `CLAUDE.md`
gotcha) has only ever been observed when an in-scope identifier's name
exactly matches an entry in `Message`'s `keys` array; keeping the names
distinct sidesteps that regardless of which storage shape you use. This also
means plain `localStorage` (as used in
[coredevices/alloy-watchface-tutorial](https://github.com/coredevices/alloy-watchface-tutorial))
is fine here too, as long as its property names don't collide with the wire
keys — the `Map` isn't required, it's just what this repo already uses.

**This applies to every object in the module, not just the settings store.**
`pixel-round` briefly shipped a `MESSAGE_KEY_TO_SETTING` lookup table (wire
key → internal key) as a plain object literal, with `Message`'s `keys` array
derived from `Object.keys(MESSAGE_KEY_TO_SETTING)`. That guarantees the
object's own property names exactly match the `keys` array — the precise
collision the gotcha describes — and it reproduced the native crash
(observed as `gabbro` boot-looping in the emulator, `pebble install`
succeeding but the connection dying moments later). The fix was making that
lookup table a `Map` too:

```js
const MESSAGE_KEY_TO_SETTING = new Map([
  ['blockSeparationPx', 'blockGapPx'],
  ['showSteps', 'stepsVisible'],
  ['showHeartRate', 'heartRateVisible'],
]);
// ...
keys: Array.from(MESSAGE_KEY_TO_SETTING.keys()),
// ...
const settingKey = MESSAGE_KEY_TO_SETTING.get(messageKey);
```

If you add a second lookup table, translation map, or any other structure
that shares property names with the wire `messageKey`s, make it a `Map` too.

If a setting affects how a render module is constructed (e.g. a layout
parameter baked in at creation time, like `pixel-round`'s block-separation
slider), rebuild the affected modules inside `onReadable` after updating the
`Map`, rather than trying to mutate an already-constructed module in place.

## Watch out for: numeric type coercion

`Clay`/`AppMessage` don't guarantee a `slider` or numeric `input` value
arrives on the watch as a JS number — it can come through as a string. Cast
explicitly per key in `onReadable` (see `blockGapPx` in `main.js`):

```js
settings.set(settingKey, settingKey === 'blockGapPx' ? Number(value) : value);
```

Forgetting this for a new numeric setting won't error — it'll just silently
produce string concatenation or `NaN` wherever the value is used in
arithmetic, which is easy to miss in testing.

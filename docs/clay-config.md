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

## 6. Wire up the watch-side (C)

Register an inbox-received handler **before** calling `app_message_open()`,
and read each setting via `dict_find(iterator, MESSAGE_KEY_<name>)` — the
`MESSAGE_KEY_*` constants are generated automatically from `messageKeys` in
`package.json` (declared as plain `extern uint32_t` globals, no extra
`#include` needed beyond `<pebble.h>`). See `main.c`'s
`inbox_received_callback` for the pattern:

```c
static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
  Tuple *weather_visible_tuple = dict_find(iterator, MESSAGE_KEY_showWeather);
  if (weather_visible_tuple) {
    s_weather_visible = weather_visible_tuple->value->int32 != 0;
  }
  // ... one `if (tuple) { ... }` block per setting; Clay always sends the
  // full settings dict on save, but treat each key as optional anyway.
}
```

If a setting affects layer visibility or content, update it directly in the
same pass (e.g. `layer_set_hidden(...)`) — there's no analogue of Alloy's
"rebuild the module" step needed here, since layers are mutated in place.

### Historical note (Alloy/Moddable)

This section covered `pebble/message`'s `Message` class and a `Map`-based
settings store when `pixel-round` was an Alloy project — see the
`CLAUDE.md` "Pebble Alloy / Moddable SDK gotchas" section (kept for
historical reference) if a future watchface deliberately chooses Alloy.

## Watch out for: numeric type coercion

`Clay`/`AppMessage` don't guarantee a `slider` or numeric `input` value
arrives on the watch as a JS number — it can come through as a string. Cast
explicitly per key in `onReadable`, e.g. for a hypothetical numeric setting:

```js
settings.set(settingKey, settingKey === 'someNumericSetting' ? Number(value) : value);
```

Forgetting this for a new numeric setting won't error — it'll just silently
produce string concatenation or `NaN` wherever the value is used in
arithmetic, which is easy to miss in testing.

# Networking (`fetch`) from a watchface

Reference: [coredevices/alloy-watchface-tutorial](https://github.com/coredevices/alloy-watchface-tutorial)
(part6). Not yet used by any watchface in this repo — this documents the
pattern for when a future feature (e.g. weather) needs it.

## 1. Add the dependency

```
yarn workspace <watchface-name> add @moddable/pebbleproxy
```

`fetch()` isn't natively available to `embeddedjs` — `@moddable/pebbleproxy`
proxies requests through the phone.

## 2. Wire up the phone-side (pkjs)

In `src/pkjs/index.js`, alongside any Clay wiring:

```js
const moddableProxy = require('@moddable/pebbleproxy');
Pebble.addEventListener('ready', moddableProxy.readyReceived);
Pebble.addEventListener('appmessage', moddableProxy.appMessageReceived);
```

## 3. Use `fetch()` on the watch-side (embeddedjs)

Once wired up, `fetch()` works as a normal async call in `main.js` or a
module — no further setup needed.

## Data source: prefer Open-Meteo over OpenWeatherMap

For weather specifically, [Open-Meteo](https://open-meteo.com/) needs no API
key and no account — just lat/lon in the query string:

```js
const url = new URL('https://api.open-meteo.com/v1/forecast');
url.search = new URLSearchParams({ latitude, longitude, current: 'temperature_2m,weather_code' });
const response = await fetch(url);
const data = await response.json();
```

This removes the API-key-storage/settings problem entirely for a first pass
at a weather module — worth defaulting to this over OpenWeatherMap unless a
feature specifically needs something Open-Meteo doesn't provide.

Get the lat/lon via the `embedded:sensor/Location` sensor (see the tutorial's
`main.js` for the `onSample` pattern), and cache the result in the settings
store between fetches rather than hitting the network on every redraw.

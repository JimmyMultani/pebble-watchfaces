# Networking from a watchface

Two patterns exist for getting network data (e.g. weather) onto a watchface.
**Prefer the phone-side pattern below** — it's what `pixel-round` actually
uses, and it's the only one confirmed to work once a watchface's XS heap is
already under pressure from fonts/modules (see the heap-ceiling gotcha in the
top-level `CLAUDE.md`).

## Preferred: fetch on the phone (pkjs), push only the result to the watch

Reference implementation: `watchfaces/pixel-round` (`src/pkjs/weather.js` +
`src/embeddedjs/main.js`), following the same approach as
[freakified/TimeStylePebble](https://github.com/freakified/TimeStylePebble).

Do the network request, JSON parsing, and any data-to-icon/category mapping
entirely in `src/pkjs/*.js` — plain phone-side JavaScript, `XMLHttpRequest`,
`navigator.geolocation`, ordinary `switch` statements — none of it runs on
the watch, so none of it is bound by the watch's XS heap. Then push only the
small, final result (a couple of integers) to the watch over the same
`pebble/message` `Message` channel already used for Clay settings.

```js
// src/pkjs/weather.js
function xhrRequest(url, type, callback) {
  var xhr = new XMLHttpRequest();
  xhr.onload = function () { callback(this.responseText); };
  xhr.open(type, url);
  xhr.send();
}

function updateWeather(useFahrenheit) {
  navigator.geolocation.getCurrentPosition(function (pos) {
    var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + pos.coords.latitude +
      '&longitude=' + pos.coords.longitude + '&current=temperature_2m,weather_code' +
      (useFahrenheit ? '&temperature_unit=fahrenheit' : '');
    xhrRequest(url, 'GET', function (responseText) {
      var json = JSON.parse(responseText);
      Pebble.sendAppMessage({
        weatherTemp: Math.round(json.current.temperature_2m),
        weatherIconIndex: iconForCode(json.current.weather_code), // your own mapping
      });
    });
  });
}

module.exports.updateWeather = updateWeather;
```

The watch side (`main.js`) has the `weatherTemp`/`weatherIconIndex` message
keys registered on its existing `Message` instance right alongside the Clay
setting keys (`MESSAGE_KEY_TO_SETTING`), and just stores whatever arrives —
no `fetch()`, no `Location`, no `JSON.parse`, no icon-mapping logic on the
watch at all. To ask the phone for a refresh (e.g. on `watch.hourchange`),
`write()` a small message back:

```js
message.write(new Map([['requestWeatherUpdate', settings.get('weatherUseFahrenheit') ? 1 : 0]]));
```

...and have `pkjs`'s `'appmessage'` listener treat any incoming message from
the watch as a refresh request. Note: `message.write()` throws if the
channel isn't writable yet (e.g. right at startup) — guard it with an
`onWritable` callback and a pending-request flag rather than a bare
try/once call; see `main.js`.

**Why not fetch() directly on the watch:** it was tried first for
`pixel-round`'s weather feature (issue #3) and reliably hit
`xsPlatform.c fxAbort memory full`, even after: dropping `URL`/
`URLSearchParams` for plain string concatenation, dropping a separate
`weather/*.js` provider module (inlining everything into `main.js`),
switching from a configurable refresh interval to a fixed cadence, and
trying every variation of packing the fetch result (object literal, packed
number, string lookup table instead of an if-chain) to minimize code size.
None of it was enough on top of `pixel-round`'s existing font/time/date
module set — `Location` + `fetch()` running *on the watch* is simply too
heavy for this app's remaining XS heap margin, regardless of how leanly it's
written. Moving the fetch off-watch entirely was the only fix that worked.

## Alternative: fetch() directly in embeddedjs (only if heap headroom allows)

Reference: [coredevices/alloy-watchface-tutorial](https://github.com/coredevices/alloy-watchface-tutorial)
(part6). Viable for a watchface that isn't already heap-constrained — verify
with the same install/logs bisection approach as above before relying on it.

```
yarn workspace <watchface-name> add @moddable/pebbleproxy
```

`fetch()` isn't natively available to `embeddedjs` — `@moddable/pebbleproxy`
proxies requests through the phone. Wire it up in `src/pkjs/index.js`:

```js
const moddableProxy = require('@moddable/pebbleproxy');
Pebble.addEventListener('ready', moddableProxy.readyReceived);
Pebble.addEventListener('appmessage', moddableProxy.appMessageReceived);
```

Then `fetch()` works as a normal async call in `main.js` or a module. Get
lat/lon via the `embedded:sensor/Location` sensor's `onSample` pattern (see
the tutorial's `main.js`).

## Data source: prefer Open-Meteo over OpenWeatherMap

For weather specifically, [Open-Meteo](https://open-meteo.com/) needs no API
key and no account — just lat/lon in the query string. This removes the
API-key-storage/settings problem entirely — worth defaulting to this over
OpenWeatherMap unless a feature specifically needs something Open-Meteo
doesn't provide.

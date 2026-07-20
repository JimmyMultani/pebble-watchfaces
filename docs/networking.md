# Networking from a watchface

Classic Pebble hardware has no on-watch internet access at all — the only
option is fetching on the phone (PebbleKit JS) and relaying the result to
the watch over `AppMessage`. This isn't a workaround, it's the only pattern
that exists on this SDK.

Reference implementation: `watchfaces/pixel-round` (`src/pkjs/weather.js` +
`src/c/main.c`), following the same approach as
[freakified/TimeStylePebble](https://github.com/freakified/TimeStylePebble)
and the vendored skill's `templates/weather-watchface.c` /
`templates/pkjs-weather.js`.

## Phone side: fetch, parse, map to a small result

Do the network request, JSON parsing, and any data-to-icon/category mapping
entirely in `src/pkjs/*.js` — plain phone-side JavaScript, `XMLHttpRequest`,
`navigator.geolocation`, ordinary `switch` statements. Then push only the
small, final result (a couple of integers) to the watch over `AppMessage`.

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

## Watch side: register keys, read the result, ask for refreshes

The watch (`main.c`) registers `weatherTemp`/`weatherIconIndex` as
`messageKeys` in `package.json` right alongside the Clay setting keys, and
just reads whatever arrives via `dict_find` in its inbox-received callback —
no fetch/parsing/icon-mapping logic on the watch at all (see
[docs/clay-config.md](clay-config.md) for the full AppMessage wiring
pattern). To ask the phone for a refresh (e.g. on the hour), send a small
message back:

```c
static void request_weather_update() {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_requestWeatherUpdate, s_use_fahrenheit ? 1 : 0);
  app_message_outbox_send();
}
```

...and have `pkjs`'s `'appmessage'` listener treat any incoming message from
the watch as a refresh request.

## Data source: prefer Open-Meteo over OpenWeatherMap

For weather specifically, [Open-Meteo](https://open-meteo.com/) needs no API
key and no account — just lat/lon in the query string. This removes the
API-key-storage/settings problem entirely — worth defaulting to this over
OpenWeatherMap unless a feature specifically needs something Open-Meteo
doesn't provide.

## Historical note (Alloy/Moddable)

`pixel-round` originally ran on Alloy/Moddable, where the same phone-fetch
pattern was necessary for a different reason: `Location` + `fetch()`
running *on the watch* (via `@moddable/pebbleproxy`) reliably exhausted the
XS JS heap on top of that app's font/time/date module set (see `CLAUDE.md`'s
Alloy gotchas section). Classic Pebble C apps don't have that heap ceiling,
but they also never had watch-side `fetch()` as an option in the first
place — the phone-relay pattern above is simply the only pattern, not a
heap-driven workaround.

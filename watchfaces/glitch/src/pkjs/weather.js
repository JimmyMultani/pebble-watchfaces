// All weather fetching/parsing/icon-mapping happens here on the phone side —
// the watch only ever receives three small integers (weatherTemp,
// weatherFeelsLike, weatherIconIndex) over AppMessage. This pattern (rather
// than fetching on the watch) follows freakified/TimeStylePebble and
// coredevices' weather-watchface template.

// Icon index order — must match the weather_resource_ids array in
// src/c/main.c's main_window_load.
var ICON_SUNNY = 0;
var ICON_PARTLY_CLOUDY = 1;
var ICON_CLOUDY = 2;
var ICON_GENERIC = 3;
var ICON_LIGHT_RAIN = 4;
var ICON_HEAVY_RAIN = 5;
var ICON_LIGHT_SNOW = 6;
var ICON_HEAVY_SNOW = 7;

function iconForCode(code) {
  switch (code) {
    case 0:
      return ICON_SUNNY;
    case 1:
    case 2:
      return ICON_PARTLY_CLOUDY;
    case 3:
      return ICON_CLOUDY;
    case 45:
    case 48:
      return ICON_GENERIC;
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
    case 61:
    case 63:
    case 80:
    case 81:
      return ICON_LIGHT_RAIN;
    case 65:
    case 66:
    case 67:
    case 82:
    case 95:
    case 96:
    case 99:
      return ICON_HEAVY_RAIN; // includes thunderstorm — no dedicated icon
    case 71:
    case 73:
    case 77:
    case 85:
      return ICON_LIGHT_SNOW;
    case 75:
    case 86:
      return ICON_HEAVY_SNOW;
    default:
      return ICON_GENERIC;
  }
}

function xhrRequest(url, type, callback, onError) {
  var xhr = new XMLHttpRequest();
  xhr.onload = function () {
    callback(this.responseText);
  };
  xhr.onerror = onError;
  xhr.open(type, url);
  xhr.send();
}

// Both the 'ready' handler and the watch's own launch-time
// requestWeatherUpdate can trigger a fetch within seconds of each other
// (see index.js). A second request for the same unit inside this window is
// dropped rather than costing another geolocation + HTTP + AppMessage.
var DEDUPE_WINDOW_MS = 60 * 1000;
// Must match WEATHER_CACHE_MAX_AGE_S in src/c/main.c -- the watch persists
// the last reading it received and treats it as fresh for the same window.
var FRESH_WINDOW_MS = 30 * 60 * 1000;
var LAST_DELIVERY_KEY = 'weather-last-delivery';

var lastStart = null;

function recordDelivery(useFahrenheit) {
  try {
    localStorage.setItem(
      LAST_DELIVERY_KEY,
      JSON.stringify({ time: Date.now(), useFahrenheit: useFahrenheit })
    );
  } catch (e) {
    // Non-fatal: worst case the next 'ready' fetches again.
  }
}

// True when a reading in this unit was successfully delivered to the watch
// within FRESH_WINDOW_MS -- i.e. the watch already has it persisted.
function hasFreshDelivery(useFahrenheit) {
  try {
    var last = JSON.parse(localStorage.getItem(LAST_DELIVERY_KEY));
    if (!last || last.useFahrenheit !== useFahrenheit) return false;
    var age = Date.now() - last.time;
    return age >= 0 && age < FRESH_WINDOW_MS;
  } catch (e) {
    return false;
  }
}

function onFetchFailed(message) {
  console.log('weather: ' + message);
  // Let the next trigger retry immediately instead of being deduped.
  lastStart = null;
}

function fetchAndSendWeather(latitude, longitude, useFahrenheit) {
  var url =
    'https://api.open-meteo.com/v1/forecast?latitude=' +
    latitude +
    '&longitude=' +
    longitude +
    '&current=temperature_2m,apparent_temperature,weather_code' +
    (useFahrenheit ? '&temperature_unit=fahrenheit' : '');

  xhrRequest(
    url,
    'GET',
    function (responseText) {
      var json;
      try {
        json = JSON.parse(responseText);
      } catch (e) {
        onFetchFailed('bad response');
        return;
      }
      Pebble.sendAppMessage(
        {
          weatherTemp: Math.round(json.current.temperature_2m),
          weatherFeelsLike: Math.round(json.current.apparent_temperature),
          weatherIconIndex: iconForCode(json.current.weather_code),
        },
        function () {
          recordDelivery(useFahrenheit);
        },
        function () {
          onFetchFailed('send to watch failed');
        }
      );
    },
    function () {
      onFetchFailed('request failed');
    }
  );
}

function updateWeather(useFahrenheit) {
  var now = Date.now();
  if (
    lastStart &&
    lastStart.useFahrenheit === useFahrenheit &&
    now - lastStart.time < DEDUPE_WINDOW_MS
  ) {
    console.log('weather: duplicate request skipped');
    return;
  }
  lastStart = { time: now, useFahrenheit: useFahrenheit };

  navigator.geolocation.getCurrentPosition(
    function (pos) {
      fetchAndSendWeather(pos.coords.latitude, pos.coords.longitude, useFahrenheit);
    },
    function (err) {
      onFetchFailed('location error: ' + err.message);
    },
    { timeout: 15000, maximumAge: 60000 }
  );
}

module.exports.updateWeather = updateWeather;
module.exports.hasFreshDelivery = hasFreshDelivery;

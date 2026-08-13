// All weather fetching/parsing/icon-mapping happens here on the phone side —
// the watch only ever receives two small integers (weatherTemp,
// weatherIconIndex) over AppMessage. This pattern (rather than fetching on
// the watch) follows freakified/TimeStylePebble and coredevices'
// weather-watchface template.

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

function xhrRequest(url, type, callback) {
  var xhr = new XMLHttpRequest();
  xhr.onload = function () {
    callback(this.responseText);
  };
  xhr.open(type, url);
  xhr.send();
}

function fetchAndSendWeather(latitude, longitude, useFahrenheit) {
  var url =
    'https://api.open-meteo.com/v1/forecast?latitude=' +
    latitude +
    '&longitude=' +
    longitude +
    '&current=temperature_2m,weather_code' +
    (useFahrenheit ? '&temperature_unit=fahrenheit' : '');

  xhrRequest(url, 'GET', function (responseText) {
    var json = JSON.parse(responseText);
    Pebble.sendAppMessage({
      weatherTemp: Math.round(json.current.temperature_2m),
      weatherIconIndex: iconForCode(json.current.weather_code),
    });
  });
}

function updateWeather(useFahrenheit) {
  navigator.geolocation.getCurrentPosition(
    function (pos) {
      fetchAndSendWeather(pos.coords.latitude, pos.coords.longitude, useFahrenheit);
    },
    function (err) {
      console.log('weather: location error: ' + err.message);
    },
    { timeout: 15000, maximumAge: 60000 }
  );
}

module.exports.updateWeather = updateWeather;

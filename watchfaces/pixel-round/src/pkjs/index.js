var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var clay = new Clay(clayConfig);
var weather = require('./weather');

Pebble.addEventListener('ready', function () {
  console.log('pixel-round pkjs ready');
  weather.updateWeather(false);
});

// The watch sends a small requestWeatherUpdate message (see main.js) whenever
// it wants a refresh (on startup and each hourchange); its value doubles as
// the current weatherUseFahrenheit setting, since the watch already has it.
Pebble.addEventListener('appmessage', function (e) {
  weather.updateWeather(e.payload.requestWeatherUpdate === 1);
});

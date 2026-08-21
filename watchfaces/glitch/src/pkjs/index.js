var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var customClay = require('./custom-clay');
var clay = new Clay(clayConfig, customClay);
var weather = require('./weather');

Pebble.addEventListener('ready', function () {
  console.log('Glitch pkjs ready');
});

// The watch sends a small requestWeatherUpdate message (see main.c) whenever
// it wants a refresh (on startup and each hour); its value doubles as the
// current weatherUseFahrenheit setting, since the watch already has it. This
// is the only weather fetch trigger -- a separate fetch from the 'ready'
// event used to race this one and always requested Celsius, so whichever
// finished last could silently overwrite a correct Fahrenheit reading with
// a mislabeled Celsius one.
Pebble.addEventListener('appmessage', function (e) {
  weather.updateWeather(e.payload.requestWeatherUpdate === 1);
});

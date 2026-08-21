var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var customClay = require('./custom-clay');
var clay = new Clay(clayConfig, customClay);
var weather = require('./weather');

// Clay only writes 'clay-settings' to localStorage once the user saves the
// config page (see @rebble/clay's getSettings) -- it doesn't push settings
// to the watch on every 'ready'. Read the persisted value here rather than
// hardcoding Celsius, which used to race the appmessage-triggered fetch
// below and could silently overwrite a correct Fahrenheit reading with a
// mislabeled Celsius one.
function getPersistedUseFahrenheit() {
  try {
    var settings = JSON.parse(localStorage.getItem('clay-settings')) || {};
    return !!settings.weatherUseFahrenheit;
  } catch (e) {
    return false;
  }
}

Pebble.addEventListener('ready', function () {
  console.log('Glitch pkjs ready');
  weather.updateWeather(getPersistedUseFahrenheit());
});

// The watch also sends a small requestWeatherUpdate message (see main.c)
// whenever it wants a refresh (on startup and each hour); its value doubles
// as the current weatherUseFahrenheit setting, since the watch already has
// it. Keeping both triggers -- rather than relying on just one -- covers
// the watch's own request getting dropped (main.c doesn't persist or retry
// it) without reintroducing the Celsius-hardcoded race the 'ready' handler
// used to cause.
Pebble.addEventListener('appmessage', function (e) {
  weather.updateWeather(e.payload.requestWeatherUpdate === 1);
});

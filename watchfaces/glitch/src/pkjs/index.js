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

// Skipped when a reading in this unit reached the watch recently -- the
// watch persists it (see main.c's WEATHER_CACHE_MAX_AGE_S), so re-fetching
// on every face relaunch would just repeat geolocation + HTTP + an inbound
// AppMessage for the same data.
Pebble.addEventListener('ready', function () {
  console.log('Glitch pkjs ready');
  var useFahrenheit = getPersistedUseFahrenheit();
  if (weather.hasFreshDelivery(useFahrenheit)) {
    console.log('weather: recent reading already on watch, skipping fetch');
    return;
  }
  weather.updateWeather(useFahrenheit);
});

// The watch also sends a small requestWeatherUpdate message (see main.c)
// whenever it wants a refresh (on startup when its persisted reading is
// stale or missing, and each hour); its value doubles as the current
// weatherUseFahrenheit setting, since the watch already has it. Keeping both
// triggers -- rather than relying on just one -- covers the watch's own
// request getting dropped (main.c doesn't retry it) without reintroducing
// the Celsius-hardcoded race the 'ready' handler used to cause. When both
// fire together on launch, updateWeather's dedupe window drops the second.
// This path deliberately ignores hasFreshDelivery: the watch asking means
// its own copy is stale or gone (e.g. app reinstalled), whatever the phone
// last recorded.
Pebble.addEventListener('appmessage', function (e) {
  weather.updateWeather(e.payload.requestWeatherUpdate === 1);
});

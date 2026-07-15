var Clay = require('@rebble/clay');
var clayConfig = require('../../config/clay-config');
var clay = new Clay(clayConfig);

Pebble.addEventListener('ready', function () {
  console.log('pixel-round pkjs ready');
});

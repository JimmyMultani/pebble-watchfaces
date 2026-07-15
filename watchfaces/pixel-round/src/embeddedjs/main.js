import Poco from 'commodetto/Poco';
import Message from 'pebble/message';
import { createRoundSafeArea } from 'roundSafeArea';
import { createTimeModule } from 'timeModule';
import { createDateModule } from 'dateModule';
import { createCompositor } from 'compositor';

const render = new Poco(screen);
const black = render.makeColor(0, 0, 0);
const white = render.makeColor(255, 255, 255);

const settings = new Map([
  ['showSteps', true],
  ['showHeartRate', false],
  ['weatherProviderId', 'openweathermap'],
  ['weatherApiKey', ''],
  ['weatherUnits', 'metric'],
  ['weatherRefreshMinutes', 30],
]);

const safeArea = createRoundSafeArea(render.width, render.height);

const timeModule = createTimeModule(render.width, render.height, safeArea);
const dateModule = createDateModule(render.width, render.height, safeArea);
const compositor = createCompositor(render, [dateModule, timeModule]);

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

const SETTINGS_MESSAGE_KEYS = [
  'showSteps',
  'showHeartRate',
  'weatherProviderId',
  'weatherApiKey',
  'weatherUnits',
  'weatherRefreshMinutes',
];

new Message({
  keys: SETTINGS_MESSAGE_KEYS,
  onReadable() {
    const payload = this.read();
    payload.forEach((value, key) => {
      settings.set(key, key === 'weatherRefreshMinutes' ? Number(value) : value);
    });
    draw(new Date());
  },
});

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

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
  ['blockSeparationPx', 2],
  ['showSteps', true],
  ['showHeartRate', false],
]);

const safeArea = createRoundSafeArea(render.width, render.height);

function buildCompositor() {
  const gapPx = settings.get('blockSeparationPx');
  const timeModule = createTimeModule(render.width, render.height, safeArea, gapPx);
  const dateModule = createDateModule(render.width, render.height, safeArea, gapPx);
  return createCompositor(render, [dateModule, timeModule]);
}

let compositor = buildCompositor();

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

const SETTINGS_MESSAGE_KEYS = ['blockSeparationPx', 'showSteps', 'showHeartRate'];

new Message({
  keys: SETTINGS_MESSAGE_KEYS,
  onReadable() {
    const payload = this.read();
    payload.forEach((value, key) => {
      settings.set(key, key === 'blockSeparationPx' ? Number(value) : value);
    });
    compositor = buildCompositor();
    draw(new Date());
  },
});

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

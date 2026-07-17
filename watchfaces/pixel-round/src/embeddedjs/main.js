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
  ['blockGapPx', 0],
  ['stepsVisible', true],
  ['heartRateVisible', false],
]);

// Internal settings keys deliberately differ from the wire messageKey names below —
// see the Message gotcha in the top-level CLAUDE.md. This lookup must be a Map, not an
// object literal — an object literal whose property names match Message's `keys` array
// triggers the same native crash the Map-based settings store is meant to avoid.
const MESSAGE_KEY_TO_SETTING = new Map([
  ['blockSeparationPx', 'blockGapPx'],
  ['showSteps', 'stepsVisible'],
  ['showHeartRate', 'heartRateVisible'],
]);

const safeArea = createRoundSafeArea(render.width, render.height);

function buildCompositor() {
  const gapPx = settings.get('blockGapPx');
  const timeModule = createTimeModule(render.width, render.height, safeArea, gapPx);
  // Below the time module's scale, the gap clamps well before the setting's max
  // (see pixelGrid.js), so other modules just treat separation as on/off.
  const dateModule = createDateModule(render.width, render.height, safeArea, gapPx > 0 ? 1 : 0);
  return createCompositor(render, [dateModule, timeModule]);
}

let compositor = buildCompositor();

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

new Message({
  keys: Array.from(MESSAGE_KEY_TO_SETTING.keys()),
  onReadable() {
    const payload = this.read();
    payload.forEach((value, messageKey) => {
      const settingKey = MESSAGE_KEY_TO_SETTING.get(messageKey);
      settings.set(settingKey, settingKey === 'blockGapPx' ? Number(value) : value);
    });
    compositor = buildCompositor();
    draw(new Date());
  },
});

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

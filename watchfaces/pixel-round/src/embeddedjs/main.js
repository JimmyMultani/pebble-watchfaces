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
  ['blockGapPx', 2],
  ['stepsVisible', true],
  ['heartRateVisible', false],
]);

// Internal settings keys deliberately differ from the wire messageKey names below —
// see the Message gotcha in the top-level CLAUDE.md.
const MESSAGE_KEY_TO_SETTING = {
  blockSeparationPx: 'blockGapPx',
  showSteps: 'stepsVisible',
  showHeartRate: 'heartRateVisible',
};

const safeArea = createRoundSafeArea(render.width, render.height);

function buildCompositor() {
  const gapPx = settings.get('blockGapPx');
  const timeModule = createTimeModule(render.width, render.height, safeArea, gapPx);
  const dateModule = createDateModule(render.width, render.height, safeArea, gapPx);
  return createCompositor(render, [dateModule, timeModule]);
}

let compositor = buildCompositor();

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

new Message({
  keys: Object.keys(MESSAGE_KEY_TO_SETTING),
  onReadable() {
    const payload = this.read();
    payload.forEach((value, messageKey) => {
      const settingKey = MESSAGE_KEY_TO_SETTING[messageKey];
      settings.set(settingKey, settingKey === 'blockGapPx' ? Number(value) : value);
    });
    compositor = buildCompositor();
    draw(new Date());
  },
});

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

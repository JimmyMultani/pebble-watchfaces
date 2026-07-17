import Poco from 'commodetto/Poco';
import parseBMF from 'commodetto/parseBMF';
import parseRLE from 'commodetto/parseRLE';
import Message from 'pebble/message';
import { createRoundSafeArea } from 'roundSafeArea';
import { createTimeModule } from 'timeModule';
import { createDateModule } from 'dateModule';
import { createCompositor } from 'compositor';

const render = new Poco(screen);
const black = render.makeColor(0, 0, 0);
const white = render.makeColor(255, 255, 255);

function getFont(name, size) {
  const font = parseBMF(new Resource(`${name}-${size}.fnt`));
  font.bitmap = parseRLE(new Resource(`${name}-${size}-alpha.bm4`));
  return font;
}

const timeFont = getFont('VisitorTT1', 112);
const dateFont = getFont('VisitorTT1', 32);

const settings = new Map([
  ['stepsVisible', true],
  ['heartRateVisible', false],
]);

// Internal settings keys deliberately differ from the wire messageKey names below —
// see the Message gotcha in the top-level CLAUDE.md. This lookup must be a Map, not an
// object literal — an object literal whose property names match Message's `keys` array
// triggers the same native crash the Map-based settings store is meant to avoid.
const MESSAGE_KEY_TO_SETTING = new Map([
  ['showSteps', 'stepsVisible'],
  ['showHeartRate', 'heartRateVisible'],
]);

const safeArea = createRoundSafeArea(render.width, render.height);

function buildCompositor() {
  const timeModule = createTimeModule(safeArea, timeFont);
  const dateModule = createDateModule(safeArea, dateFont);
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
      settings.set(settingKey, value);
    });
    compositor = buildCompositor();
    draw(new Date());
  },
});

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

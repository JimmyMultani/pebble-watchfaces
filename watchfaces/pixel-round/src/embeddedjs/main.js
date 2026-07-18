import Poco from 'commodetto/Poco';
import parseBMF from 'commodetto/parseBMF';
import parseRLE from 'commodetto/parseRLE';
import Message from 'pebble/message';
import { createRoundSafeArea } from 'roundSafeArea';
import { createTimeModule, HORIZONTAL_NUDGE_PX as TIME_HORIZONTAL_NUDGE_PX } from 'timeModule';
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
const weatherFont = getFont('VisitorTT1', 24);

const settings = new Map([
  ['stepsVisible', true],
  ['heartRateVisible', false],
  ['weatherVisible', true],
  ['weatherUseFahrenheit', false],
  ['weatherTempReading', null],
  ['weatherIconIndexReading', 0],
]);

// Internal settings keys deliberately differ from the wire messageKey names below —
// see the Message gotcha in the top-level CLAUDE.md. This lookup must be a Map, not an
// object literal — an object literal whose property names match Message's `keys` array
// triggers the same native crash the Map-based settings store is meant to avoid.
const MESSAGE_KEY_TO_SETTING = new Map([
  ['showSteps', 'stepsVisible'],
  ['showHeartRate', 'heartRateVisible'],
  ['showWeather', 'weatherVisible'],
  ['weatherUseFahrenheit', 'weatherUseFahrenheit'],
  ['weatherTemp', 'weatherTempReading'],
  ['weatherIconIndex', 'weatherIconIndexReading'],
]);

const safeArea = createRoundSafeArea(render.width, render.height);

// Weather data is fetched entirely on the phone side (src/pkjs/weather.js —
// geolocation + Open-Meteo + WMO-code-to-icon mapping) and pushed to the
// watch as two small integers over the same Message channel used for Clay
// settings. The watch never touches Location/fetch()/JSON.parse/URL at all.
// Confirmed via extensive bisection that this app's XS heap ceiling (see
// CLAUDE.md) can't afford that pipeline running on the watch itself, no
// matter how it's written — moving it off-watch entirely is the only fix.
const WEATHER_ICON_SIZE = 24;
const weatherIcons = parseRLE(new Resource('weather-icons-alpha.bm4'));

const weatherModule = {
  isEnabled() {
    return Boolean(settings.get('weatherVisible'));
  },
  draw(renderer, ctx) {
    // Right edge of the time module's HH/MM block for *this* frame's actual
    // digits — Visitor TT1 isn't perfectly monospace (e.g. "3" renders wider
    // than "2"), so a hardcoded edge measured from one screenshot was wrong
    // for other digit pairs; compute it fresh each draw instead. getTextWidth
    // over-reports vs actual ink (see timeModule.js), so this errs toward
    // more gap, not overlap.
    const hourText = String(ctx.date.getHours()).padStart(2, '0');
    const minuteText = String(ctx.date.getMinutes()).padStart(2, '0');
    const timeRowWidth = Math.max(renderer.getTextWidth(hourText, timeFont), renderer.getTextWidth(minuteText, timeFont));
    const timeBlockRightEdge = safeArea.centerX + timeRowWidth / 2 + TIME_HORIZONTAL_NUDGE_PX;
    // Centered in the gap between the time block's right edge and the safe
    // area's right edge, not right-aligned to either.
    const columnCenterX = Math.round((timeBlockRightEdge + safeArea.centerX + safeArea.safeRadius) / 2);
    const tempReading = settings.get('weatherTempReading');
    if (tempReading === null) {
      const text = 'Loading…';
      const width = renderer.getTextWidth(text, weatherFont);
      renderer.drawText(text, weatherFont, ctx.color, Math.round(columnCenterX - width / 2), safeArea.centerY);
      return;
    }
    const unit = settings.get('weatherUseFahrenheit') ? 'F' : 'C';
    const text = `${tempReading}°${unit}`;
    const width = renderer.getTextWidth(text, weatherFont);
    const blockHeight = WEATHER_ICON_SIZE + 4 + weatherFont.height;
    const iconY = Math.round(safeArea.centerY - blockHeight / 2);
    const textY = iconY + WEATHER_ICON_SIZE + 4;
    renderer.drawGray(
      weatherIcons,
      ctx.color,
      Math.round(columnCenterX - WEATHER_ICON_SIZE / 2),
      iconY,
      settings.get('weatherIconIndexReading') * WEATHER_ICON_SIZE,
      0,
      WEATHER_ICON_SIZE,
      WEATHER_ICON_SIZE
    );
    renderer.drawText(text, weatherFont, ctx.color, Math.round(columnCenterX - width / 2), textY);
  },
};

function buildCompositor() {
  const timeModule = createTimeModule(safeArea, timeFont);
  const dateModule = createDateModule(safeArea, dateFont);
  return createCompositor(render, [dateModule, timeModule, weatherModule]);
}

let compositor = buildCompositor();

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

let weatherRequestPending = false;

function trySendWeatherRequest() {
  if (!weatherRequestPending) return;
  try {
    message.write(new Map([['requestWeatherUpdate', settings.get('weatherUseFahrenheit') ? 1 : 0]]));
    weatherRequestPending = false;
  } catch (e) {
    // Message channel isn't writable yet — retry once onWritable fires.
  }
}

const message = new Message({
  keys: Array.from(MESSAGE_KEY_TO_SETTING.keys()).concat(['requestWeatherUpdate']),
  onReadable() {
    const payload = this.read();
    payload.forEach((value, messageKey) => {
      const settingKey = MESSAGE_KEY_TO_SETTING.get(messageKey);
      if (settingKey) settings.set(settingKey, value);
    });
    compositor = buildCompositor();
    draw(new Date());
  },
  onWritable() {
    trySendWeatherRequest();
  },
});

function requestWeatherUpdate() {
  weatherRequestPending = true;
  trySendWeatherRequest();
}

watch.addEventListener('minutechange', (e) => draw(e.date));
watch.addEventListener('hourchange', requestWeatherUpdate);
draw(new Date());
requestWeatherUpdate();

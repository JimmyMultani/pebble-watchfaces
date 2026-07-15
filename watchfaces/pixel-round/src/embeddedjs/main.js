import Poco from 'commodetto/Poco';
import { createRoundSafeArea } from 'roundSafeArea';
import { createTimeModule } from 'timeModule';
import { createDateModule } from 'dateModule';
import { createCompositor } from 'compositor';

const render = new Poco(screen);
const black = render.makeColor(0, 0, 0);
const white = render.makeColor(255, 255, 255);

const safeArea = createRoundSafeArea(render.width, render.height);
const timeModule = createTimeModule(render.width, render.height, safeArea);
const dateModule = createDateModule(render.width, render.height, safeArea);
const compositor = createCompositor(render, [dateModule, timeModule]);

function draw(date) {
  compositor.drawFrame(date, { background: black, foreground: white });
}

watch.addEventListener('minutechange', (e) => draw(e.date));
draw(new Date());

import { createPixelGrid } from 'pixelGrid';
import { drawGlyphText, measureGlyphText } from 'drawGlyphText';

const PIXEL_SCALE = 3;
const GAP_PX = 2;
const START_Y = 20;

const MONTH_ABBR = [
  'JAN',
  'FEB',
  'MAR',
  'APR',
  'MAY',
  'JUN',
  'JUL',
  'AUG',
  'SEP',
  'OCT',
  'NOV',
  'DEC',
];

export function createDateModule(screenWidth, screenHeight, safeArea, gapPx = GAP_PX) {
  const grid = createPixelGrid(screenWidth, screenHeight, PIXEL_SCALE, gapPx);

  function isEnabled() {
    return true;
  }

  function draw(render, ctx) {
    const text =
      MONTH_ABBR[ctx.date.getMonth()] + ' ' + String(ctx.date.getDate()).padStart(2, '0');
    const widthPx = measureGlyphText(text) * PIXEL_SCALE;
    const xPx = safeArea.centeredX(widthPx);
    const gx = Math.round(xPx / PIXEL_SCALE);
    const gy = Math.round(START_Y / PIXEL_SCALE);
    drawGlyphText(grid, render, text, gx, gy, ctx.color);
  }

  return { isEnabled, draw };
}

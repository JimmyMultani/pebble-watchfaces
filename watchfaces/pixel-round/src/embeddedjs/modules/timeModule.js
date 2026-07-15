import { createPixelGrid } from 'pixelGrid';
import { drawGlyphText, measureGlyphText } from 'drawGlyphText';
import { GLYPH_HEIGHT } from 'glyphMap';

const PIXEL_SCALE = 12;
const GAP_PX = 2;
const START_Y = 51;
const ROW_GAP = 8;

export function createTimeModule(screenWidth, screenHeight, safeArea, gapPx = GAP_PX) {
  const grid = createPixelGrid(screenWidth, screenHeight, PIXEL_SCALE, gapPx);
  const rowHeightPx = GLYPH_HEIGHT * PIXEL_SCALE;
  const row1Y = START_Y;
  const row2Y = START_Y + rowHeightPx + ROW_GAP;

  function isEnabled() {
    return true;
  }

  function drawRow(render, text, yPx, color) {
    const widthPx = measureGlyphText(text) * PIXEL_SCALE;
    const xPx = safeArea.centeredX(widthPx);
    const gx = Math.round(xPx / PIXEL_SCALE);
    const gy = Math.round(yPx / PIXEL_SCALE);
    drawGlyphText(grid, render, text, gx, gy, color);
  }

  function draw(render, ctx) {
    const hours = String(ctx.date.getHours()).padStart(2, '0');
    const minutes = String(ctx.date.getMinutes()).padStart(2, '0');
    drawRow(render, hours, row1Y, ctx.color);
    drawRow(render, minutes, row2Y, ctx.color);
  }

  return { isEnabled, draw };
}

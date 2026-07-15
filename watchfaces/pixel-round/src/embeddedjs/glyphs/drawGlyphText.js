import { getGlyph, GLYPH_WIDTH, GLYPH_HEIGHT } from 'glyphMap';

const DEFAULT_SPACING = 1;

export function measureGlyphText(text, spacing = DEFAULT_SPACING) {
  if (text.length === 0) return 0;
  return text.length * (GLYPH_WIDTH + spacing) - spacing;
}

export function drawGlyphText(pixelGrid, render, text, gx, gy, color, spacing = DEFAULT_SPACING) {
  let cursorX = gx;
  for (let i = 0; i < text.length; i++) {
    const glyph = getGlyph(text[i]);
    for (let row = 0; row < GLYPH_HEIGHT; row++) {
      const rowBits = glyph[row];
      for (let col = 0; col < GLYPH_WIDTH; col++) {
        if (rowBits[col] === '1') {
          pixelGrid.drawPixel(render, cursorX + col, gy + row, color);
        }
      }
    }
    cursorX += GLYPH_WIDTH + spacing;
  }
}

const ROW_STEP_RATIO = 0.7;
// Visitor TT1's reported getTextWidth runs wider than its actual rendered ink
// (extra right-side bearing), which skews centeredX's midpoint left of true
// center — most visible at this module's large point size. Tuned empirically
// against on-device screenshots; see docs/bitmap-fonts.md. Exported so other
// modules (e.g. weatherModule.js) can compute this block's true right edge.
export const HORIZONTAL_NUDGE_PX = 6;

export function createTimeModule(safeArea, font) {
  const rowStep = font.height * ROW_STEP_RATIO;
  const blockHeight = rowStep + font.height;
  const row1Y = Math.round(safeArea.centerY - blockHeight / 2);
  const row2Y = Math.round(row1Y + rowStep);

  function isEnabled() {
    return true;
  }

  function drawRow(render, text, y, color) {
    const width = render.getTextWidth(text, font);
    render.drawText(text, font, color, safeArea.centeredX(width) + HORIZONTAL_NUDGE_PX, y);
  }

  function draw(render, ctx) {
    const hours = String(ctx.date.getHours()).padStart(2, '0');
    const minutes = String(ctx.date.getMinutes()).padStart(2, '0');
    drawRow(render, hours, row1Y, ctx.color);
    drawRow(render, minutes, row2Y, ctx.color);
  }

  return { isEnabled, draw };
}

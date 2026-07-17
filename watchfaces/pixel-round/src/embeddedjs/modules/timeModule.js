const ROW_STEP_RATIO = 0.7;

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
    render.drawText(text, font, color, safeArea.centeredX(width), y);
  }

  function draw(render, ctx) {
    const hours = String(ctx.date.getHours()).padStart(2, '0');
    const minutes = String(ctx.date.getMinutes()).padStart(2, '0');
    drawRow(render, hours, row1Y, ctx.color);
    drawRow(render, minutes, row2Y, ctx.color);
  }

  return { isEnabled, draw };
}

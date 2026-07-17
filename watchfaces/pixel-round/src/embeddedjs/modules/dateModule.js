const TOP_MARGIN = 14;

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

export function createDateModule(safeArea, font) {
  const y = Math.round(safeArea.centerY - safeArea.safeRadius) + TOP_MARGIN;

  function isEnabled() {
    return true;
  }

  function draw(render, ctx) {
    const text =
      MONTH_ABBR[ctx.date.getMonth()] + ' ' + String(ctx.date.getDate()).padStart(2, '0');
    const width = render.getTextWidth(text, font);
    render.drawText(text, font, ctx.color, safeArea.centeredX(width), y);
  }

  return { isEnabled, draw };
}

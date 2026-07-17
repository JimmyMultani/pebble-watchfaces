// This is a box-origin offset, not the rendered gap itself — Visitor TT1 at
// this size renders its ink ~7px below the glyph box's nominal top, so 20
// (not roundSafeArea.js's MODULE_GAP_PX, 18) is what actually lands the
// rendered gap to timeModule at MODULE_GAP_PX. Tuned empirically via a
// screenshot pixel-bbox measurement; re-tune if the font, size, or
// timeModule's position changes. Not imported directly since dateModule.js
// doesn't otherwise reference it — see the heap-ceiling gotcha in CLAUDE.md
// for why unused bindings aren't added speculatively.
const TOP_MARGIN = 20;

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

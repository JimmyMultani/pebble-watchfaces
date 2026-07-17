// This is a box-origin offset, not the rendered gap itself — Visitor TT1 at
// this size renders its ink ~7px below the glyph box's nominal top, so 20
// (not roundSafeArea.js's MODULE_GAP_PX, 18) is what actually lands the
// rendered gap to timeModule at MODULE_GAP_PX. Tuned empirically via a
// screenshot pixel-bbox measurement; re-tune if the font, size, or
// timeModule's position changes. Not imported directly since dateModule.js
// doesn't otherwise reference it — see the heap-ceiling gotcha in CLAUDE.md
// for why unused bindings aren't added speculatively.
const TOP_MARGIN = 20;

// Visitor TT1's space glyph is ~7x wider than its inter-letter spacing at
// this size (measured: 22px vs ~3px via a screenshot column-scan) — drawn
// explicitly instead of relying on a literal ' ' in the string, same pattern
// as timeModule.js's tuned row spacing. Re-measure if the font/size changes.
const MONTH_DAY_GAP_PX = 8;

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
    const month = MONTH_ABBR[ctx.date.getMonth()];
    const day = String(ctx.date.getDate()).padStart(2, '0');
    const monthWidth = render.getTextWidth(month, font);
    const dayWidth = render.getTextWidth(day, font);
    const totalWidth = monthWidth + MONTH_DAY_GAP_PX + dayWidth;
    const startX = safeArea.centeredX(totalWidth);
    render.drawText(month, font, ctx.color, startX, y);
    render.drawText(day, font, ctx.color, startX + monthWidth + MONTH_DAY_GAP_PX, y);
  }

  return { isEnabled, draw };
}

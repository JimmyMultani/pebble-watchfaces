// Standard visual gap this face uses between adjacent elements (and between
// an element and the screen edge) — e.g. the date-to-time gap tuned in
// dateModule.js. Future modules (a bottom battery pill, side heart-rate/
// weather pills) should reuse this rather than a new magic number, then
// apply their own font-specific correction on top the same way dateModule.js
// does, verified via a screenshot pixel-bbox measurement.
export const MODULE_GAP_PX = 18;

export function createRoundSafeArea(screenWidth, screenHeight, margin = 6) {
  const centerX = screenWidth / 2;
  const centerY = screenHeight / 2;
  const safeRadius = Math.min(centerX, centerY) - margin;

  function maxWidthAtDy(dy) {
    return 2 * Math.sqrt(Math.max(0, safeRadius * safeRadius - dy * dy));
  }

  function centeredX(width) {
    return centerX - width / 2;
  }

  return { centerX, centerY, safeRadius, maxWidthAtDy, centeredX };
}

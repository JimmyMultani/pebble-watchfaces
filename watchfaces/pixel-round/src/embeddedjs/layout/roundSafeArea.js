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

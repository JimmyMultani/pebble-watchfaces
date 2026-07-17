export const DEFAULT_PIXEL_SCALE = 4;
export const DEFAULT_GAP_PX = 2;

export function createPixelGrid(
  screenWidth,
  screenHeight,
  pixelScale = DEFAULT_PIXEL_SCALE,
  gapPx = DEFAULT_GAP_PX
) {
  const gridWidth = Math.floor(screenWidth / pixelScale);
  const gridHeight = Math.floor(screenHeight / pixelScale);
  const gap = Math.min(gapPx, pixelScale - 1);
  const dotSize = Math.max(1, pixelScale - gap);
  const dotOffset = Math.floor(gap / 2);

  function drawPixel(render, gx, gy, color) {
    render.fillRectangle(
      color,
      gx * pixelScale + dotOffset,
      gy * pixelScale + dotOffset,
      dotSize,
      dotSize
    );
  }

  return { pixelScale, gridWidth, gridHeight, dotSize, drawPixel };
}

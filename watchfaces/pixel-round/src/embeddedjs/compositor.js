export function createCompositor(render, modules) {
  function drawFrame(date, colors) {
    render.begin(0, 0, render.width, render.height);
    render.fillRectangle(colors.background, 0, 0, render.width, render.height);
    for (let i = 0; i < modules.length; i++) {
      const module = modules[i];
      if (module.isEnabled()) module.draw(render, { date, color: colors.foreground });
    }
    render.end();
  }

  return { drawFrame };
}

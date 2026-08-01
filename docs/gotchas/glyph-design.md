# Font/glyph design gotchas (classic SDK)

Rasterization and redesign lessons from building `pixel-round`'s custom
5x7-grid digits and alphabet. See also
[font-resource-pipeline.md](font-resource-pipeline.md) for build/resource-
level font issues.

- **Any glyph with small, isolated "on" regions (not connected to a larger
  solid mass) rasterizes as a scrambled checkerboard on-device, at any
  point size.** A true dot-matrix design (separated circular dots with a
  gap around each) looked correct at 112px but rendered as broken noise at
  32px/14px. Same failure as this font's stock `%` glyph, which has two
  small circular holes and hits identical corruption at every size tested
  — not our design to redraw, so the battery value just drops the `%`
  suffix instead. **Fix:** use solid, edge-to-edge connected cells instead
  — adjacent "on" cells merge into one shape and rasterize cleanly at
  every size actually used. True dot-matrix-with-gaps styling is only
  realistically safe at large sizes (~100px+); budget a separate
  glyph/font for smaller sizes rather than reusing the same outlines.
- **Grid-based glyph redesigns need square cells and updated advance
  widths, not just correct on/off patterns.** Three easy-to-miss mistakes,
  all invisible in a single-glyph Pillow preview but obvious on-device or
  in a multi-character string: (1) non-square cells (e.g. 100×70 units)
  render every glyph visibly squashed — cells must be equal width/height
  in font units, even if the overall design box has to shrink to fit; (2)
  narrowing a glyph's outline without updating its `hmtx` advance width
  (`font['hmtx'].metrics[name] = (advance, lsb)` via `fontTools`) leaves
  stale trailing space from the old, wider glyph; (3) putting all
  advance-width padding on the right side (`lsb = 0`) renders centered
  text (`GTextAlignmentCenter`) visibly left-of-center, since the ink
  cluster sits left-biased within its own advance box — split the padding
  evenly instead (`lsb = (advance - glyph_width) / 2`).
- **Diagonal, corner-touching glyph cells (`K`, `M`, `Q`, `V`, `W`, `X`,
  `Z`) are a different failure mode from fully isolated cells**, even
  though both look identical in a static grid-pattern preview. Cells that
  share only a corner still share a vertex, which is apparently enough for
  Pebble's rasterizer — confirmed via an on-device screenshot at 14px (the
  smallest size actually used) showing clean rendering with no
  checkerboard artifacts. Don't assume a Pillow preview alone confirms
  this (it understates severity at small sizes, per the checkerboard
  gotcha above) — a quick on-device screenshot is cheap insurance before
  trusting a diagonal glyph shape at the smallest font size it'll render
  at.
- **A digit/glyph shape redesign is hard to get right by guessing or from
  memory of a reference image — iterate with the user directly.** Repeated
  attempts to match a reference face's digit shapes from description
  alone (a slashed zero's exact fold, a dot-matrix approach, guessed 5x7
  patterns) each needed correction. What worked: publishing an Artifact
  with a live, clickable 5x7 grid editor (cells toggle on/off, live
  pattern-string output) so the user could match their own reference
  exactly and paste the resulting row patterns back — turned repeated
  guessing into one round of direct input. Also worth remembering: the
  `Read` tool renders an image to the assistant, not the user's screen —
  sharing an actual visual with the user requires publishing it (e.g. via
  Artifact), not just reading it.
- **Patching a grid-based glyph set doesn't stop at the glyphs that
  changed shape — check glyphs whose *sizing* was implicitly tied to the
  old design.** After redrawing digits (5x7 grid, 420-unit advance) and
  then all 26 uppercase letters the same way, the untouched stock `space`
  glyph (advance 600, sized for the font's original ~500-wide design)
  suddenly read as visibly oversized next to the new letters — only
  visible once letters existed to compare against, since dates/times
  alone don't contain spaces. Fix: rescale `space` proportionally
  (`hmtx.metrics['space'] = (420, 0)`), same `fontTools` pattern as the
  redrawn glyphs. After any grid/advance-width redesign, grep `hmtx` for
  any unpatched glyph (whitespace, punctuation) whose width was set
  relative to the old design.

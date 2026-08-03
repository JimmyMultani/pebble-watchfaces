# Vector icon conversion gotchas (SVG → PDC)

Converting `pebble-dev/iconography` weather SVGs to Pebble Draw Command
(`.pdc`) resources for `pixel-round` (issue #40), via
`.claude/skills/pebble-watchface/scripts/svg2pdc.py`.

- **Runtime (non-precise) PDC strokes made adjacent shapes touch on-device.**
  weather-cloudy.pdc's two cloud puffs (3 SVG units apart in the source art)
  rendered merged. This was misdiagnosed at the time as
  `prv_adjust_stroked_line_width` (`graphics_line.c`) rounding even runtime
  stroke widths up to the next odd value — a real firmware behavior, but
  irrelevant here: that quantizer lives in the plain line-drawing path, not
  the one PDC *precise*-path stroke commands use. Don't assume a firmware
  quirk found in one draw path applies to a different one without checking.
- **Manual "stroke-to-fill" reconstruction (a rectangle per segment plus a
  joint shape at every vertex, all emitted as plain filled Path commands
  with no runtime stroke) was built to route around the above
  misdiagnosis, and fought an unwinnable two-sided tradeoff.** Thick enough
  to avoid the firmware's non-AA fill callback dropping thin fills
  (`gpath_draw_filled_with_cb` insets every scanline span by 1px per side,
  collapsing any ≤2px-wide quad/wedge to nothing) directly fought thin
  enough to match the source SVGs' actual line weight and keep close
  geometry from visually merging. Every joint style tried had its own
  failure mode: circles have an integer-only radius (forced minimum ate an
  entire tight gap), squares don't cover the wedge at every turn angle
  (angle-dependent gaps → dashing), and miter wedges — geometrically exact
  regardless of angle — have a cross-section that shrinks with a shallow
  turn, so a shallow-enough joint dashes independent of how thick the
  quads themselves are.
- **Confirm proportions against *all* icons, not just the one you're
  fixing.** Bumping stroke thickness to stop two shapes touching fixed
  that icon but visibly fattened every other icon's line weight past the
  source SVGs' — only caught by rendering the generated `.pdc` geometry
  next to the source SVG for the full icon set side by side, not by
  eyeballing a single on-device screenshot.
- **The actual fix: use PDC's native precise-path (type 3) stroke *and*
  fill in one command, and stop reconstructing strokes manually at all.**
  Confirmed by parsing a real published watchface's own `.pdc` resources
  (`freakified/TimeStylePebble`, `resources/data/*.pdc`): each icon shape
  is a single precise-path command with `stroke_width` taken directly from
  the source art (unmodified) and *both* `fill_color` and `stroke_color`
  set, so Pebble's firmware draws the fill and strokes the outline
  (correct joins included) in one pass — no manual joint geometry needed.
  Regenerating this repo's icons the same way produced files byte-identical
  in size to TimeStyle's own, and fixed the touching/dashing/proportion
  problems simultaneously. The official reference tool
  (`pebble-examples/cards-example/tools/svg2pdc.py`) supports exactly this
  via its `--precise` flag — it was available the whole time.
- **A precise coordinate's fill can truncate inconsistently with a plain
  coordinate's — but only when the two are mixed in the same image.**
  `gpath_fill_precise_internal` truncates every precise coordinate via
  `raw_value >> 3` (floor, not round) before filling. That's a real
  behavior, but harmless on its own: it's a fixed, consistent floor applied
  uniformly to every command. It only caused visible speckling in an
  earlier approach that mixed precise fill quads with separate
  plain-rounded (different rounding rule) joint circles in the same icon.
- **`gdraw_command_set_fill_color` alone isn't enough to retint an icon
  that uses native stroke+fill** — also call
  `gdraw_command_set_stroke_color`, or the stroke keeps whatever placeholder
  color the converter baked in regardless of the current theme.

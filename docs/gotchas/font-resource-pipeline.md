# Font resource pipeline gotchas (classic SDK)

Build- and resource-level font issues — how Pebble's font tooling
(`fontgen.py`, `resource_generator_font.py`) converts a TTF into a device
font, as distinct from glyph *design* issues (see
[glyph-design.md](glyph-design.md)).

- **Custom font resources have a max glyph size** (`MAX_FONT_GLYPH_SIZE`,
  256–512 depending on platform) — a full-character-set TTF at a large
  `pixelHeight` (e.g. 112px, used for `pixel-round`'s time digits) fails
  the build with `Exception: Glyph too large!` on whichever character
  happens to be widest. Fix: add `"characterRegex"` to the font resource
  entry to restrict it to only the characters actually used at that size
  (e.g. `"[0-9]"` for a digits-only display).
- **A from-scratch font's `unitsPerEm` choice has real, non-obvious
  consequences beyond glyph size.** `pixel-round`'s `PixelRound.ttf`
  (`scripts/build_font.py`) uses `unitsPerEm = 490` (7 rows × 70
  units/cell), with the glyph grid filling the entire em — this makes a
  font resource's `pixelHeight` equal the actual rendered glyph height in
  pixels exactly, no scale-factor guessing. The tradeoff: every
  `pixelHeight` used must be a multiple of 7, or a cell's physical size
  lands on a fractional pixel and adjacent same-row "on" cells can get a
  stray 1px gap (confirmed by raw pixel-row scanning, not just eyeballing
  a screenshot — a resized crop can visually mask a 1px gap). Separately,
  `ascent = pixelHeight`/`descent = 0` means `graphics_draw_text` renders
  ink starting at *exactly* the given `GRect`'s top edge, with no implicit
  vertical centering — every Y position needs to be computed as direct
  top-of-ink placement (`content_top + gap`), not assumed to center within
  a taller box. Before adding any new `pixelHeight`, check it's a multiple
  of the grid's row count; before assuming a box centers its text,
  check whether the font provides that margin implicitly.
- **Pebble's font resource pipeline rasterizes with FreeType's monochrome
  hinting target (`FT_LOAD_MONOCHROME | FT_LOAD_TARGET_MONO`), not the
  antialiased path a Pillow preview uses — and for a custom
  `fontTools`-authored font with no real hint program, this can make
  FreeType's autohinter snap glyph advances to a size-specific value
  wildly different from the font's own `hmtx`.** Showed up as a
  consistent +6px gap between letters, but only at `pixelHeight` 32 and 24
  — 14px and 112px fonts were unaffected. Root-caused by calling FreeType
  directly (`freetype-py`, same flags as `fontgen.py`) at each pixel size:
  nearly every patched glyph snaps to the same rounded advance regardless
  of its actual design width, while a Pillow render or FreeType's default
  (non-mono) target reproduces the intended `hmtx` value exactly. This is
  the autohinter reacting to synthetic square-cell outlines (uniform stem
  width, no typical serif/x-height structure) — not a font-internal
  hinting table (confirmed by stripping `fpgm`/`prep` entirely and getting
  the same broken values). **Fix:** set the font resource's per-resource
  `"trackingAdjust"` integer field in `package.json` (values derived from
  the measured delta at each size) to cancel the inflation exactly. If any
  glyph set in this font gets redrawn again, or a new `pixelHeight` is
  added, re-measure with this same `freetype-py` method — Pillow's preview
  and the raw `hmtx` values don't predict on-device spacing here.
- **Not every pixel size hits the mono-hinting bug above — probing a range
  with `freetype-py` first finds genuinely clean sizes.** When bumping the
  badge font from 14px, most candidate sizes 15–22px also mismatched
  between mono and default load targets (inconsistent, glyph-dependent
  sign/magnitude — not a clean single `trackingAdjust` fix), but 18px,
  20px, and 22px came back with zero mismatches. Picked 18px instead of
  reaching for a `trackingAdjust` workaround at a broken size — cheaper
  and exact rather than approximated. Before adding any new font resource
  at a new `pixelHeight`, probe it first and prefer a clean size if one
  exists nearby.
- **`graphics_text_layout_get_content_size` understates the width actually
  needed to render a 5+ character string with `PixelRound.ttf`, and a
  `GRect` sized tightly to that measured width makes `graphics_draw_text`
  silently drop the string's *leading* character.** Root-caused by
  reproducing the same drop with plain ASCII of the same length in an
  identically-tight box — proving the bug was about box width being too
  close to the (understated) measured value for longer strings, not about
  the specific characters, UTF-8, or centering math. Fix: pad the box
  generously (measured width + 40px) rather than sizing tightly to the
  measured value. When debugging a similar rendering drop, confirm the
  exact byte content reaching `graphics_draw_text` first (`APP_LOG` the
  raw bytes) before assuming the render call itself is misbehaving.
- **`graphics_draw_text` silently drops a string's leading character
  whenever it contains this font's `°` (degree) glyph specifically** — a
  separate bug from the box-width one above (fixing that padding didn't
  fix `"-15°C"`). Wider boxes, alignment changes, and forcing the glyph's
  TrueType bounding box to span the full em (via an invisible anchor
  square) all failed to fix it. Resolved by removing `°` from the font and
  the weather display entirely (bare number for Celsius, `<N>F` for
  Fahrenheit) — same treatment already given to the stock font's buggy `%`
  glyph — rather than continuing to chase a Pebble-internal rendering bug
  with no more application-level diagnostic leverage. A manually-drawn
  circle (`graphics_draw_circle`) instead of a font glyph is the untried
  next option if a degree symbol is needed again.

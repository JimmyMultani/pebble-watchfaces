# pebble-watchfaces

This repo uses Yarn v4 (Berry) with real Yarn workspaces — see `README.md`.

Pebble SDK/tool/Python versions are pinned in `.pebble-sdk-version`, `.pebble-tool-version`, and `.python-version` — both local dev and the emulator smoke test CI job read these files, so bump the version there rather than hardcoding it elsewhere.

## Default: classic Pebble C SDK via the vendored skill

New watchfaces (and `Glitch`, being migrated) target the **classic
Pebble C SDK** (`main.c` + `Window`/`Layer`, no `"projectType": "moddable"`),
not Alloy/Moddable. Use the vendored
`.claude/skills/pebble-watchface/SKILL.md` skill for the full
research → design → implement → build → test → deliver workflow, and
`watchfaces/glitch/` (basic time+date, weather via AppMessage + pkjs, Clay
settings) as the reference implementation. See
`.claude/skills/pebble-watchface/VENDORED.md` for provenance/license notes
on the skill.

This sidesteps two Alloy-specific problems: the XS JS heap ceiling (classic
C apps are real native binaries with normal memory management, not a JS
bytecode mod with a fixed 512-slot heap), and the `PocoGrayBitmapDraw`
gabbro crash (issue #6 — a different rendering stack entirely; classic C's
`fonts_load_custom_font()` doesn't go through Poco).
It also means `health_service_*` (steps/heart rate) is directly callable
from `main.c` — no FFI wall, unlike Alloy's mod-injection build (see issue
#4's closing comment for why that wall exists).

### Classic SDK gotchas found migrating Glitch

Full write-ups (root cause, fix, how each was confirmed) are split by
topic under `docs/gotchas/`. Summary below, grouped the same way.

**Font/glyph design** — [docs/gotchas/glyph-design.md](docs/gotchas/glyph-design.md)
- Glyphs with small isolated "on" regions (dot-matrix look, the stock `%` glyph) rasterize as a checkerboard on-device at any size — use solid, edge-to-edge connected cells instead.
- Grid-glyph redesigns need square cells, explicit `hmtx` advance widths, and evenly-split left/right side bearing, or spacing/centering silently breaks.
- Diagonal, corner-touching glyph cells (`K`, `M`, `X`, ...) are safe on-device (unlike fully isolated cells) — but confirm with a quick on-device screenshot, not just a Pillow preview.
- Digit/glyph shape redesigns are hard to get right from memory of a reference — publish a live Artifact grid editor and let the user paste exact patterns back.
- After a grid/advance-width glyph redesign, also check untouched glyphs (e.g. `space`) whose width was sized relative to the old design.

**Font resource pipeline** — [docs/gotchas/font-resource-pipeline.md](docs/gotchas/font-resource-pipeline.md)
- Custom fonts have a max glyph size — restrict large `pixelHeight` fonts to the characters actually used via `"characterRegex"`.
- A from-scratch font's `unitsPerEm` choice has non-obvious consequences: making it a multiple of the glyph grid's row count avoids fractional-cell rendering gaps, and `ascent = pixelHeight`/`descent = 0` means no implicit vertical centering — every Y position must be computed as top-of-ink placement.
- Pebble's font pipeline uses FreeType's mono-hinting target, which can inflate a custom font's glyph advances at specific `pixelHeight`s — measure with `freetype-py` and correct via `"trackingAdjust"` in `package.json`.
- Not every pixel size hits the mono-hinting bug — probe candidate sizes with `freetype-py` before adding a new `pixelHeight`, and prefer a clean size over a `trackingAdjust` workaround.
- `graphics_text_layout_get_content_size` understates the width needed for 5+ character strings in `PixelRound.ttf` — a tightly-sized `GRect` silently drops the leading character; pad generously.
- `graphics_draw_text` silently drops a string's leading character whenever it contains this font's `°` glyph specifically — removed `°` from the font/weather display entirely rather than chase the Pebble-internal bug further.

**Layout math** — [docs/gotchas/layout-math.md](docs/gotchas/layout-math.md)
- Narrow corner-bracket badges can overlap the time digits on `emery` (tighter safe-area than `gabbro`) — use a dedicated smaller badge font, and encode extra states as a second icon rather than growing the text.
- Symmetric left/right layout math: derive one offset magnitude and apply `center ± offset` — computing each side independently can desync by 1px on integer division.
- gabbro's real display is 260×260, not 180×180 — check actual SDK platform dimensions before hand-deriving layout constants from a screen size.

**Emulator quirks** — [docs/gotchas/emulator-quirks.md](docs/gotchas/emulator-quirks.md)
- `emu-steps` reaches `health_service_sum_today()` and fires `HealthEventMovementUpdate`, but back-to-back injections can be throttled — `emu-heart-rate` still never reaches `health_service_peek_current_value()`, so note live heart rate as unverified pending real hardware.
- `emu-battery` (`--percent` and `--charging`) propagates to both `battery_state_service_peek()` and the subscribed handler on the current toolchain.
- QEMU's SDL emulator window can freeze on a stale frame across repeated `pebble install`s even though the framebuffer is current — `pebble kill` then reinstall to force a fresh window; a *partial*-redraw artifact (a genuinely corrupted glyph) can still survive that, fixable by nudging the window's position to force SDL to fully repaint.
- To stress-test badge content growth, hardcode the test value at the C source rather than relying on `pebble send-app-message`/Clay sync, which can race with pkjs's own settings sync in the emulator — and if the same value is also set from a live AppMessage handler, pin it there too, or that handler overwrites the hardcoded default within seconds.
- `pebble screenshot`/`pebble logs` can fail outright (handshake timeout) in a sandboxed dev environment even though `pebble install` works fine — fall back to macOS `screencapture`, with the window focus-switch and the capture issued in one `osascript` call so a separate Bash call can't let the terminal steal focus back first.

**Build & resources** — [docs/gotchas/build-and-resources.md](docs/gotchas/build-and-resources.md)
- Bitmap resources need hard binary alpha (threshold to fully opaque/transparent) — antialiased PNGs come back corrupted after Pebble's PNG→pbl-png conversion.
- `package.json` `pebble` block changes (e.g. `messageKeys`) need `pebble clean` first, or generated headers go stale.
- `@rebble/clay`'s `select` always sends a string, never a number — read via `tuple->value->cstring` + `atoi()`, not `->value->int32`.

**Vector icon conversion (SVG → PDC)** — [docs/gotchas/vector-icon-conversion.md](docs/gotchas/vector-icon-conversion.md)
- A firmware quirk found in one draw path (runtime line-stroke width quantization) doesn't necessarily apply to another (PDC precise-path stroking) — confirm which code path is actually in play before routing around a "bug."
- Manually reconstructing a stroke as fill geometry (segment quads + joints) fights an unwinnable thick-enough-to-fill-cleanly vs. thin-enough-to-match-the-source tradeoff — every joint style (circle/square/miter-wedge) has its own failure mode.
- The actual fix: emit PDC precise-path (type 3) commands with both `fill_color` and `stroke_color` set directly from the source SVG's own stroke-width, and let Pebble's firmware draw the stroke (joins included) natively — confirmed by matching a real published watchface's own `.pdc` byte structure (`freakified/TimeStylePebble`). No manual joint geometry needed.
- When fixing one icon's geometry, re-render the *whole* icon set against its source SVGs side by side, not just the one on-device screenshot — a thickness fix for one icon can visibly distort every other icon's proportions.
- Retinting a native stroke+fill icon needs both `gdraw_command_set_fill_color` and `gdraw_command_set_stroke_color` — fill alone leaves the stroke stuck at its baked-in placeholder color.

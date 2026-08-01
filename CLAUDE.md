# pebble-watchfaces

This repo uses Yarn v4 (Berry) with real Yarn workspaces — see `README.md`.

Pebble SDK/tool/Python versions are pinned in `.pebble-sdk-version`, `.pebble-tool-version`, and `.python-version` — both local dev and the emulator smoke test CI job read these files, so bump the version there rather than hardcoding it elsewhere.

## Default: classic Pebble C SDK via the vendored skill

New watchfaces (and `pixel-round`, being migrated) target the **classic
Pebble C SDK** (`main.c` + `Window`/`Layer`, no `"projectType": "moddable"`),
not Alloy/Moddable. Use the vendored
`.claude/skills/pebble-watchface/SKILL.md` skill for the full
research → design → implement → build → test → deliver workflow, and
`tutorials/c-watchface-tutorial/` (parts 1–6: basic time+date, weather via
AppMessage + pkjs, Clay settings) as the reference implementation. See
`.claude/skills/pebble-watchface/VENDORED.md` for provenance/license notes
on both.

This sidesteps two Alloy-specific problems documented below: the XS JS heap
ceiling (classic C apps are real native binaries with normal memory
management, not a JS bytecode mod with a fixed 512-slot heap), and the
`PocoGrayBitmapDraw` gabbro crash (issue #6 — a different rendering stack
entirely; classic C's `fonts_load_custom_font()` doesn't go through Poco).
It also means `health_service_*` (steps/heart rate) is directly callable
from `main.c` — no FFI wall, unlike Alloy's mod-injection build (see issue
#4's closing comment for why that wall exists).

### Classic SDK gotchas found migrating pixel-round

Full write-ups (root cause, fix, how each was confirmed) live in
[docs/classic-sdk-gotchas.md](docs/classic-sdk-gotchas.md). Summary:

- Custom fonts have a max glyph size — restrict large `pixelHeight` fonts to the characters actually used via `"characterRegex"`.
- Bitmap resources need hard binary alpha (threshold to fully opaque/transparent) — antialiased PNGs come back corrupted after Pebble's PNG→pbl-png conversion.
- `package.json` `pebble` block changes (e.g. `messageKeys`) need `pebble clean` first, or generated headers go stale.
- Emulator health-data injection (`emu-steps`, `emu-heart-rate`) doesn't propagate to `health_service_*` reads on this pinned SDK — verify what compiles/branches correctly, note live values as unverified pending real hardware.
- `emu-battery --percent` works; `--charging` doesn't propagate, and the subscribe event never fires — poll `battery_state_service_peek()` on a timer instead.
- Narrow corner-bracket badges can overlap the time digits on `emery` (tighter safe-area than `gabbro`) — use a dedicated smaller badge font, and encode extra states as a second icon rather than growing the text.
- Glyphs with small isolated "on" regions (dot-matrix look, the stock `%` glyph) rasterize as a checkerboard on-device at any size — use solid, edge-to-edge connected cells instead.
- Grid-glyph redesigns need square cells, explicit `hmtx` advance widths, and evenly-split left/right side bearing, or spacing/centering silently breaks.
- Digit/glyph shape redesigns are hard to get right from memory of a reference — publish a live Artifact grid editor and let the user paste exact patterns back.
- `@rebble/clay`'s `select` always sends a string, never a number — read via `tuple->value->cstring` + `atoi()`, not `->value->int32`.
- Symmetric left/right layout math: derive one offset magnitude and apply `center ± offset` — computing each side independently can desync by 1px on integer division.
- After a grid/advance-width glyph redesign, also check untouched glyphs (e.g. `space`) whose width was sized relative to the old design.
- Diagonal, corner-touching glyph cells (`K`, `M`, `X`, ...) are safe on-device (unlike fully isolated cells) — but confirm with a quick on-device screenshot, not just a Pillow preview.
- Pebble's font pipeline uses FreeType's mono-hinting target, which can inflate a custom font's glyph advances at specific `pixelHeight`s — measure with `freetype-py` and correct via `"trackingAdjust"` in `package.json`.
- Not every pixel size hits the mono-hinting bug — probe candidate sizes with `freetype-py` before adding a new `pixelHeight`, and prefer a clean size over a `trackingAdjust` workaround.
- To stress-test badge content growth, hardcode the test value at the C source rather than relying on `pebble send-app-message`/Clay sync, which can race with pkjs's own settings sync in the emulator.
- A from-scratch font's `unitsPerEm` choice has non-obvious consequences: making it a multiple of 7 (`pixelHeight % 7 == 0`) avoids fractional-cell rendering gaps, and `ascent = pixelHeight`/`descent = 0` means no implicit vertical centering — every Y position must be computed as top-of-ink placement.
- gabbro's real display is 260×260, not 180×180 — check actual SDK platform dimensions before hand-deriving layout constants from a screen size.
- `graphics_text_layout_get_content_size` understates the width needed for 5+ character strings in `PixelRound.ttf` — a tightly-sized `GRect` silently drops the leading character; pad generously.
- `graphics_draw_text` silently drops a string's leading character whenever it contains this font's `°` glyph specifically — removed `°` from the font/weather display entirely rather than chase the Pebble-internal bug further.
- QEMU's SDL emulator window can freeze on a stale frame across repeated `pebble install`s even though the framebuffer is current — `pebble kill` then reinstall to force a fresh window.

## Pebble Alloy / Moddable SDK gotchas (historical — only applies if a future watchface uses Alloy)

`pixel-round` has migrated off Alloy to the classic C SDK above, so these
no longer apply day-to-day. Kept in case a future watchface deliberately
chooses Alloy/Moddable (e.g. for Poco 2D primitives) — full write-ups in
[docs/alloy-gotchas.md](docs/alloy-gotchas.md), covering: a native-level
crash in `pebble/message`'s `Message` constructor triggered by identifier-name
collisions or closure-wrapped settings stores; the Clay settings-config
pattern ([docs/clay-config.md](docs/clay-config.md)); phone-side (pkjs)
data fetching being required, not optional, because on-watch
`fetch()`/`Location` blows the XS JS heap ceiling
([docs/networking.md](docs/networking.md)); the `commodetto` bitmap-font
pattern ([docs/bitmap-fonts.md](docs/bitmap-fonts.md)); the fixed
512-slot embeddedjs heap with no safe way to raise it; and an npm/Yarn
lockfile-corruption footgun on every `pebble build` (mitigated by
`.npmrc`'s `save=false`/`package-lock=false` plus a pre-commit hook
backstop).

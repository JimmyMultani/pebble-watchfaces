# Bitmap fonts vs. hand-rolled glyphs

`pixel-round` currently draws text with a hand-rolled glyph grid
(`src/embeddedjs/glyphs/glyphMap.js` + `drawGlyphText.js`) — each character is
a literal array of `'0'`/`'1'` bitmap-string rows, drawn one logical pixel at
a time through `pixelGrid`. That's fine for the current blocky low-res
aesthetic and needs no asset pipeline, but it doesn't scale well to a full
character set or a less chunky typeface.

For a real pixel/bitmap typeface, follow the pattern from
[coredevices/alloy-watchface-tutorial](https://github.com/coredevices/alloy-watchface-tutorial)
(part6) instead:

## 1. Add the font as a resource

Drop a `.ttf`/`.otf` under `src/embeddedjs/assets/`, then declare it in
`manifest.json`'s `resources` block per size needed:

```json
"resources": {
  "*-alpha": [
    { "source": "./assets/Jersey10-Regular", "size": 56, "monochrome": true, "blocks": ["Basic Latin"] },
    { "source": "./assets/Jersey10-Regular", "size": 24, "monochrome": true, "blocks": ["Basic Latin"] }
  ]
}
```

The Moddable build tooling rasterizes the font at each declared `size` into
a BMF (`.fnt`) + RLE-compressed bitmap (`.bm4`) pair at build time.

## 2. Load it in embeddedjs

```js
import parseBMF from 'commodetto/parseBMF';
import parseRLE from 'commodetto/parseRLE';

function getFont(name, size) {
  const font = parseBMF(new Resource(`${name}-${size}.fnt`));
  font.bitmap = parseRLE(new Resource(`${name}-${size}-alpha.bm4`));
  return font;
}

const timeFont = getFont('Jersey10-Regular', 56);
```

## 3. Draw with it

`render.drawText(str, font, color, x, y)` and `render.getTextWidth(str, font)`
work the same as with Poco's built-in system fonts (e.g. `new render.Font('Gothic-Regular', 18)`)
— no change needed at the call site once the font object is loaded this way.

## When to reach for this

Switch `pixel-round`'s glyph rendering to this pattern if we need a fuller
character set (lowercase, punctuation) or a less blocky look than the
current hand-rolled grid supports — it's more setup than `glyphMap.js` but
scales to any pixel typeface instead of one hand-authored per character.

## Confirmed: gabbro's Poco port does support this (issue #6 follow-up)

Issue #6 originally hit `CROAK: unexpected PocoGrayBitmapDraw` when trying
this pattern and left it an open question whether `gabbro`'s Poco port
could draw grayscale/anti-aliased bitmap fonts at all. Re-tested against
the currently pinned SDK (`4.17`) / tool (`5.0.39`):

- Building `coredevices/alloy-watchface-tutorial`'s `part6` standalone
  (its actual `Jersey10-Regular.ttf`, the exact manifest snippet above,
  `parseBMF`/`parseRLE`) and installing it on the `gabbro` emulator works
  fine — no crash, text renders correctly.
- Wiring that same font-loading code into `pixel-round`'s current
  `main.js` as-is (on top of the existing `timeModule`/`dateModule`/
  `compositor`/`pixelGrid`/`glyphMap` module set) makes the emulator go
  unresponsive after install (`pebble screenshot`/`pebble logs` both time
  out on the very first handshake, no crash log ever reaches the tool).
- Trimming `pixel-round`'s manifest down to just `main.js` + the font
  code (temporarily dropping the other modules) made the exact same
  font-loading code render fine again.

So the `CROAK`/hang isn't a `gabbro` Poco limitation — it's `pixel-round`
hitting the XS heap ceiling documented in the top-level `CLAUDE.md`
("already right up against the XS JS heap ceiling"). Adopting this font
pattern in `pixel-round` for real will need that heap-ceiling problem
solved first (see the `ModdableCreationRecord` open question in
`CLAUDE.md`), not just the font pipeline itself.

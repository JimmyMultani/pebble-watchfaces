# Bitmap fonts

`pixel-round` renders time and date with a real bitmap typeface (currently
Visitor TT1, `src/embeddedjs/assets/VisitorTT1.ttf`) via Pebble's
`parseBMF`/`parseRLE` pipeline, following the pattern from
[coredevices/alloy-watchface-tutorial](https://github.com/coredevices/alloy-watchface-tutorial)
(part6). It previously used a hand-rolled 5x6 glyph grid
(`glyphs/glyphMap.js` + `drawGlyphText.js`, drawn through `pixelGrid.js`) —
those were removed when switching to a real font; see the heap-ceiling
finding below for why that removal was necessary, not just a cleanup.

## 1. Add the font as a resource

Drop a `.ttf`/`.otf` under `src/embeddedjs/assets/`, then declare it in
`manifest.json`'s `resources` block per size needed:

```json
"resources": {
  "*-alpha": [
    { "source": "./assets/VisitorTT1", "size": 112, "monochrome": true, "blocks": ["Basic Latin"] },
    { "source": "./assets/VisitorTT1", "size": 20, "monochrome": true, "blocks": ["Basic Latin"] }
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

const timeFont = getFont('VisitorTT1', 112);
```

## 3. Draw with it

`render.drawText(str, font, color, x, y)` and `render.getTextWidth(str, font)`
work the same as with Poco's built-in system fonts (e.g. `new render.Font('Gothic-Regular', 18)`).
The loaded `Font` object also exposes `height`/`ascent` (see
`typings/commodetto/Poco.d.ts` in the SDK), which `timeModule.js`/
`dateModule.js` use to position rows — `drawText`'s `y` is the top of the
glyph box, not a text baseline, so stacking rows means adding `font.height`
per row rather than computing a baseline offset.

## Watch out for: getTextWidth vs. actual rendered ink

`getTextWidth`'s reported advance width isn't guaranteed to match a font's
actual rendered ink width — Visitor TT1 specifically carries extra
right-side bearing, so centering purely off `getTextWidth` (`centerX -
width/2`) lands consistently left of true center. This was invisible at
`dateModule.js`'s small size (~1-2px, measured via a screenshot pixel-bbox
check) but a clearly visible ~6px at `timeModule.js`'s large size —
confirmed by comparing each rendered row's actual ink bounding box (via
Pillow on a `pebble screenshot` capture) against the screen's true center,
not just eyeballing it. `timeModule.js`'s `HORIZONTAL_NUDGE_PX` corrects
for this; it's a constant tuned against this specific font at this
specific size, not a generic fix — re-measure if the font or size changes.

## Adding a new pixel typeface later

Swapping fonts means: drop the new `.ttf` under `assets/`, update the
`resources` block's `source`/`size` entries, and change the `getFont(...)`
call sites in `main.js`. No changes needed in `timeModule.js`/
`dateModule.js` — they only depend on the `Font` object's `drawText`/
`getTextWidth`/`height` contract, not on which typeface backs it.

## Why the old glyph grid had to go (issue #6 / heap ceiling)

Issue #6 originally hit `CROAK: unexpected PocoGrayBitmapDraw` when trying
this pattern and left it an open question whether `gabbro`'s Poco port
could draw grayscale/anti-aliased bitmap fonts at all. Investigation (PR
#20) found:

- Building `coredevices/alloy-watchface-tutorial`'s `part6` standalone
  works fine on `gabbro` — no crash, text renders correctly.
- Wiring the same font-loading code into `pixel-round`'s `main.js` on top
  of the *old* `timeModule`/`dateModule`/`compositor`/`pixelGrid`/
  `glyphMap` module set made the emulator go unresponsive after install.
- Trimming the manifest down to just `main.js` + the font code made the
  exact same font-loading code render fine again.

So the crash was never a `gabbro` Poco limitation — it was `pixel-round`
hitting the XS heap ceiling documented in the top-level `CLAUDE.md`
("already right up against the XS JS heap ceiling", 512 fixed slots, no
`incremental` growth). Removing `pixelGrid.js`/`glyphMap.js`/
`drawGlyphText.js` (nothing else used them once time/date moved to the
real font) freed enough heap for `parseBMF`/`parseRLE` and the font
resources to load without a native heap fix.

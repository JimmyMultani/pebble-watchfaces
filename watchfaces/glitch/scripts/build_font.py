"""Builds resources/fonts/PixelRound.ttf from scratch.

Run from this directory: `python3 build_font.py`. Requires `fontTools`
(`pip install fonttools`).

Contains exactly the 40 glyphs this watchface ever draws (A-Z, 0-9, space,
hyphen, colon, slash) plus the mandatory .notdef -- see the "PixelRound.ttf" section of
../README.md for why this replaced patching glyphs into the inherited
VisitorTT1.ttf stock font. No "degree" glyph -- see the comment on
SYMBOL_PATTERNS below.
"""

import os

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

OUT = os.path.join(os.path.dirname(__file__), "..", "resources", "fonts", "PixelRound.ttf")

CELL = 70
ROWS = 7
# The 7-row grid fills the entire em (ratio == 1.0), so a resource's
# pixelHeight in package.json equals the actual rendered glyph height in
# pixels, exactly. Must stay a multiple of 7 -- see README/CLAUDE.md for
# why a non-multiple pixelHeight can split an "on" cell's shared edge with
# its neighbor onto two different rounded pixel boundaries.
UNITS_PER_EM = CELL * ROWS  # 490

# The 0-9 patterns were drawn by hand to match the digits in M8's published
# screenshots (https://github.com/rdnt/m8, by Tasos Papalyras) -- see
# ../resources/fonts/THIRD_PARTY_NOTICES.md. The A-Z patterns are original
# to this watchface.
DIGIT_LETTER_PATTERNS = {
    'zero':  ["11111", "10001", "10011", "10101", "11001", "10001", "11111"],
    'one':   ["00100", "11100", "00100", "00100", "00100", "00100", "11111"],
    'two':   ["11111", "00001", "00001", "11111", "10000", "10000", "11111"],
    'three': ["11111", "00001", "00001", "11111", "00001", "00001", "11111"],
    'four':  ["10001", "10001", "10001", "11111", "00001", "00001", "00001"],
    'five':  ["11111", "10000", "10000", "11111", "00001", "00001", "11111"],
    'six':   ["11111", "10000", "10000", "11111", "10001", "10001", "11111"],
    'seven': ["11111", "00001", "00001", "00001", "00001", "00001", "00001"],
    'eight': ["01111", "10001", "10001", "11111", "10001", "10001", "11110"],
    'nine':  ["11111", "10001", "10001", "11111", "00001", "00001", "00001"],
    'A': ["11111", "10001", "10001", "11111", "10001", "10001", "10001"],
    'B': ["11111", "10001", "10001", "11110", "10001", "10001", "11111"],
    'C': ["11111", "10000", "10000", "10000", "10000", "10000", "11111"],
    'D': ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    'E': ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    'F': ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    'G': ["11111", "10000", "10000", "10011", "10001", "10001", "11111"],
    'H': ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    'I': ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    'J': ["11111", "00001", "00001", "00001", "10001", "10001", "01111"],
    'K': ["10001", "10001", "10010", "11100", "10010", "10001", "10001"],
    'L': ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    'N': ["10001", "11001", "10101", "10101", "10011", "10001", "10001"],
    'O': ["11111", "10001", "10001", "10001", "10001", "10001", "11111"],
    'P': ["11111", "10001", "10001", "11111", "10000", "10000", "10000"],
    'Q': ["11111", "10001", "10001", "10001", "10101", "10010", "11101"],
    'R': ["11111", "10001", "10001", "11110", "10001", "10001", "10001"],
    'S': ["11111", "10000", "10000", "11111", "00001", "00001", "11111"],
    'T': ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    'U': ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    'V': ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    'X': ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    'Y': ["10001", "10001", "10001", "11111", "00001", "00001", "11111"],
    'Z': ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
}
WIDE_PATTERNS = {
    'M': ["1000001", "1100011", "1010101", "1001001", "1000001", "1000001", "1000001"],
    'W': ["1000001", "1000001", "1000001", "1001001", "1010101", "1100011", "1000001"],
}
# New symbol glyph -- a short middle bar -- not matched against any
# reference image, open to iteration. No "degree" glyph: graphics_draw_text
# silently drops the leading character of any string containing it in a
# narrow badge box, isolated via extensive A/B testing (box width/position/
# alignment/glyph-bounds fixes all failed to help) -- see CLAUDE.md. Same
# treatment as the "%" glyph dropped from weather/battery text elsewhere:
# work around the display, not the underlying bug.
SYMBOL_PATTERNS = {
    'hyphen': ["000", "000", "000", "111", "000", "000", "000"],
    # One column wide, so a "19:42" sunrise/sunset time stays narrow enough
    # for a narrow badge. Each dot is one whole cell, not a dot-matrix speck.
    'colon': ["0", "1", "0", "0", "0", "1", "0"],
    # High/low separator ("14/6"). Diagonal cells touch at corners, which
    # renders cleanly on-device (same as K/X), unlike isolated cells.
    'slash': ["001", "001", "010", "010", "010", "100", "100"],
}

CODEPOINTS = {
    'space': 0x20, 'hyphen': 0x2D, 'colon': 0x3A, 'slash': 0x2F,
    'zero': ord('0'), 'one': ord('1'), 'two': ord('2'), 'three': ord('3'), 'four': ord('4'),
    'five': ord('5'), 'six': ord('6'), 'seven': ord('7'), 'eight': ord('8'), 'nine': ord('9'),
}
for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZ":
    CODEPOINTS[ch] = ord(ch)


# Glyphs whose ink doesn't reach both the top and bottom of the 7-row grid
# (hyphen and colon, now that degree has been removed -- see SYMBOL_PATTERNS
# above) end up with a bounding box shorter than every other glyph's
# (0..UNITS_PER_EM). This was tried as a fix for a real Pebble text-layout
# bug (graphics_draw_text silently dropping a string's leading character
# whenever the degree glyph appeared later in it, regardless of box
# width/position/alignment) but didn't actually resolve it for degree --
# that glyph was removed from the font entirely instead (see CLAUDE.md for
# the full elimination process). Kept here for hyphen as cheap, harmless
# consistency with every other glyph's bounds, not because it's confirmed
# necessary. Force via a 1x1-unit square (imperceptible at any pixelHeight
# actually used) at the grid's bottom-left and top-right corners; a true
# zero-area point contour gets silently dropped by TTGlyphPen, so this is
# the smallest contour that reliably survives and still expands the bbox.
SHORT_GLYPHS = {'hyphen', 'colon'}


def build_glyph(pattern, force_full_height=False):
    cols = len(pattern[0])
    design_w = cols * CELL
    advance = design_w + CELL  # 1-cell gap between characters
    lsb = (advance - design_w) // 2  # centers the glyph in its advance box

    pen = TTGlyphPen(None)
    if force_full_height:
        pen.moveTo((lsb, 0))
        pen.lineTo((lsb + 1, 0))
        pen.lineTo((lsb + 1, 1))
        pen.lineTo((lsb, 1))
        pen.closePath()
        top = ROWS * CELL
        pen.moveTo((lsb, top - 1))
        pen.lineTo((lsb + 1, top - 1))
        pen.lineTo((lsb + 1, top))
        pen.lineTo((lsb, top))
        pen.closePath()
    for pattern_row, row_str in enumerate(pattern):
        grid_row_from_bottom = (ROWS - 1) - pattern_row
        for col, ch in enumerate(row_str):
            if ch != '1':
                continue
            x0 = col * CELL + lsb
            y0 = grid_row_from_bottom * CELL
            pen.moveTo((x0, y0))
            pen.lineTo((x0 + CELL, y0))
            pen.lineTo((x0 + CELL, y0 + CELL))
            pen.lineTo((x0, y0 + CELL))
            pen.closePath()
    return pen.glyph(), advance, lsb


glyphs = {}
metrics = {}
glyph_order = ['.notdef']

# .notdef: a simple filled box so it's visually obvious if it ever shows up
# by mistake -- this app should never actually reference glyph index 0.
pen = TTGlyphPen(None)
pen.moveTo((70, 70))
pen.lineTo((140, 70))
pen.lineTo((140, 140))
pen.lineTo((70, 140))
pen.closePath()
glyphs['.notdef'] = pen.glyph()
metrics['.notdef'] = (420, 70)

all_patterns = {}
all_patterns.update(DIGIT_LETTER_PATTERNS)
all_patterns.update(WIDE_PATTERNS)
all_patterns.update(SYMBOL_PATTERNS)

for name, pattern in all_patterns.items():
    g, advance, lsb = build_glyph(pattern, force_full_height=name in SHORT_GLYPHS)
    glyphs[name] = g
    metrics[name] = (advance, lsb)
    glyph_order.append(name)

# space: no ink, advance matches a standard glyph box (1 letter-width).
glyphs['space'] = TTGlyphPen(None).glyph()
metrics['space'] = (420, 0)
glyph_order.append('space')

cmap = {cp: name for name, cp in CODEPOINTS.items()}

fb = FontBuilder(UNITS_PER_EM, isTTF=True)
fb.setupGlyphOrder(glyph_order)
fb.setupCharacterMap(cmap)
fb.setupGlyf(glyphs)
fb.setupHorizontalMetrics(metrics)
fb.setupHorizontalHeader(ascent=UNITS_PER_EM, descent=0, lineGap=0)
fb.setupNameTable({'familyName': 'Pixel Round', 'styleName': 'Regular'})
fb.setupOS2(sTypoAscender=UNITS_PER_EM, sTypoDescender=0, sTypoLineGap=0,
            usWinAscent=UNITS_PER_EM, usWinDescent=0, sxHeight=UNITS_PER_EM, sCapHeight=UNITS_PER_EM)
fb.setupPost()

fb.save(OUT)
print("saved", OUT)
print("size:", os.path.getsize(OUT), "bytes")
print("glyph count:", len(glyph_order))

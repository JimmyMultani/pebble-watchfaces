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

- **Custom font resources have a max glyph size** (`MAX_FONT_GLYPH_SIZE`,
  256–512 depending on platform) — a full-character-set TTF at a large
  `pixelHeight` (e.g. 112px, used for `pixel-round`'s time digits) fails the
  build with `Exception: Glyph too large!` on whichever character happens to
  be widest. Fix: add `"characterRegex"` to the font resource entry to
  restrict it to only the characters actually used at that size (e.g.
  `"[0-9]"` for a digits-only display) — no need for the full Basic Latin
  block if the font's only ever showing digits.
- **Bitmap resources need hard (binary) alpha, not antialiased/soft alpha**.
  A PNG with genuine antialiased edges (partial alpha values, or RGB values
  that don't match the intended alpha channel 1:1) comes back visibly
  corrupted/garbled after Pebble's own PNG→pbl-png resource conversion —
  confirmed by rendering the raw converted bitmap and comparing to the
  source file (which looked fine on its own via PIL/`sips`). This isn't
  about `memoryFormat` — explicitly setting `"8Bit"` didn't help. The fix
  that worked: threshold every pixel to either fully opaque
  (255,255,255,255) or fully transparent (0,0,0,0) before declaring it as a
  bitmap resource (a hard cutoff at alpha ≥ 128, via Pillow). This bit
  `pixel-round`'s weather icon sprite, which was originally built for the
  Alloy/Moddable `commodetto`/RLE pipeline (a different renderer with
  different expectations around alpha) and carried over its antialiased
  edges unchanged.
- The waf incremental-build staleness note lower in this file (skipping
  recompiling `src/c/*.c` after an edit) also applies to config-level
  changes on the classic SDK — e.g. adding entries to `messageKeys` or
  `resources` in `package.json` without a `pebble clean` first can leave
  `build/include/message_keys.auto.h` stale (empty/outdated `MESSAGE_KEY_*`
  declarations) even though the `.c` definitions file regenerates
  correctly, causing `'MESSAGE_KEY_X' undeclared` compile errors that look
  like a config mistake. Run `pebble clean` after any `package.json`
  `pebble` block change, not just C source changes.
- **The emulator's synthetic health-data injection (`pebble emu-steps
  <count>`, `pebble emu-heart-rate <bpm>`) doesn't propagate to
  `health_service_*` reads**, at least on this pinned SDK/`pebble-tool`
  combination (SDK 4.17, `pebble-tool` v5.0.39). Confirmed via
  `pixel-round`'s real step-counter wiring (issue #2): the command exits
  with no error, `health_service_metric_accessible()` correctly reports
  `HealthServiceAccessibilityMaskAvailable` throughout, but
  `health_service_sum_today(HealthMetricStepCount)` and
  `health_service_peek_current_value(HealthMetricHeartRateBPM)` both stay
  `0` no matter how long simulated time is advanced afterward (tried up to
  a 20-minute jump via `pebble emu-set-time`) — ruling out a lag/aggregation
  delay. The bundled firmware (`.../gabbro/qemu/qemu_micro_flash.bin`)
  does contain `activity_test_set_steps_history`/`activity_test_*` debug
  symbols, suggesting the actual test-data hook is a different, currently
  unwired mechanism, not the `QEMU_PROTOCOL_HEALTH_METRIC`/`_HEART_RATE`
  packets `pebble-tool` sends. Also note capability declaration
  (`"health"` in `package.json`) doesn't gate emulator-side accessibility
  either — `health_service_metric_accessible()` reported `Available` even
  with `"health"` removed from `capabilities` and a fresh
  `pebble wipe`/reinstall, so permission-style gating isn't emulator-testable
  here (same as `"location"`'s behavior for weather). Real step/heart-rate
  values should still work correctly on physical hardware — this only
  affects local emulator verification. When wiring a `health_service_*`
  feature, verify what you *can* here (capability compiles and runs
  without crashing, the accessibility check branches correctly, the
  fallback path renders), and call out in the PR that live-value display
  is unverified pending a real device.
- **`pebble emu-battery --percent N` does propagate** to
  `battery_state_service_peek()`/`_sum_today()`-style reads — unlike the
  health-metric injection above, this one is genuinely emulator-testable,
  confirmed while wiring `pixel-round`'s battery badge (issue #5). But its
  `--charging` flag does not: `battery_state_service_peek().is_charging`
  stayed `false` across repeated `--charging` injections and long
  simulated-time jumps, even though `.charge_percent` updated correctly
  from the same command. Also note: `battery_state_service_subscribe()`'s
  event handler never actually fired on either injection (confirmed via
  temporary logging) — only a direct `battery_state_service_peek()` polled
  on a timer (e.g. the existing per-minute `tick_handler`) picked up the
  change. Don't rely on the subscribed event alone for emulator testing;
  poll `_peek()` periodically as well (real hardware may behave
  differently — this wasn't re-verified on a physical Pebble).
- **A 4-5 character value in one of the narrow corner-bracket badges
  (`draw_narrow_badge`) can visually overlap the time digits on `emery`**
  (rectangular, narrower than `gabbro`'s round safe-area) even though the
  same string fits fine on `gabbro`. Root cause: the badge's horizontal
  center is the midpoint between the time block's (conservatively
  estimated) edge and the safe-area edge, and on `emery` that gap is only
  ~27px — already almost fully consumed by the 24px icon alone, leaving
  very little room for a same-size text value beside it. A plain
  clamp-to-screen-edge fix (keeping the badge from clipping off the true
  screen edge) isn't sufficient on its own — it just pushes the overlap
  onto the time digits instead. Confirmed via `pixel-round`'s battery
  badge (a `"100%"`/`"100%+"` value) and, once actually populated with
  real (not placeholder) data, the pre-existing weather badge too (a
  `"18°C"`-style value) — this wasn't caught earlier because prior testing
  happened to screenshot before the phone-side weather fetch completed, so
  it only ever rendered the narrow `".."` placeholder in earlier
  screenshots. Fix that worked: a dedicated smaller font
  (`FONT_VISITOR_TT1_14`, loaded as `s_badge_font`) used only for these two
  narrow badges' text (not the wider steps row, which has full row width
  and doesn't need it). Even at the smaller font, a genuinely wider string
  (adding a `"+"` charging suffix to `"100%"`) still overlapped — the fix
  there was to encode that extra state in a second icon bitmap (a charging
  variant with a small bolt mark) instead of growing the text at all, so
  the badge's value never exceeds `"100%"`'s width. If a badge's content
  ever needs to grow again, re-run the same build → install → screenshot →
  pixel-scan check on `emery` specifically (it's the tighter platform) with
  real (not placeholder) data before considering it done.
- **Any glyph with small, isolated "on" regions (not connected to a larger
  solid mass) rasterizes as a scrambled checkerboard on-device, regardless
  of point size.** First attempt at redesigning `pixel-round`'s time digits
  to match a reference used a true dot-matrix look — a 5x7 grid where each
  "on" cell is a small separated circle/octagon with a gap around it. That
  looked correct at 112px (each dot ~14x10px, enough for a solid
  anti-aliased interior) but rendered as broken noise at 32px/14px (each
  dot only 1-3px, almost entirely "edge," no interior). It also explained a
  **pre-existing** bug: this font's stock `%` glyph has two tiny circular
  "holes," and hits the identical corruption — confirmed to happen at
  *any* size actually tested (14px included, not just 24px as first
  assumed after mistakenly checking the weather badge's `°` glyph instead
  of `%` itself). **Fix that shipped:** abandon the gapped-dot design
  entirely. Digits are a solid 5x7 grid instead — each "on" cell is a full
  square filling its cell edge-to-edge, so adjacent "on" cells merge into
  one connected shape (same technique as the rest of this blocky font,
  just on a taller 5-wide-by-7-tall grid instead of the original 5x5) —
  this rasterizes cleanly at every size actually used (14/24/32/112px), no
  separate font file needed. The stock `%` glyph's bug has no such fix
  available (it's not our design to redraw) — the battery value just drops
  the `%` suffix and shows a bare number instead. If a digit or symbol ever
  needs true dot-matrix-with-gaps styling, it's realistically only safe at
  large sizes (roughly 100px+) — budget for a separate glyph/font at
  smaller sizes rather than reusing the same outlines.
- **Grid-based glyph redesigns need square cells and updated advance
  widths, not just correct on/off patterns.** Two follow-on mistakes made
  while building the solid 5x7 digits above, both easy to miss in a Pillow
  preview but obvious on-device: (1) first pass used non-square cells
  (100 units wide × 70 tall, to fit the available 500×490 design space)
  which rendered every digit visibly squashed vertically — cells must be
  square (equal width/height in font units) for on-screen pixels to be
  square, which may mean the glyph's overall design box has to shrink
  (here: 70×70 cells, 350×490 overall, versus the original 500×500) rather
  than assuming the original bounding box has room. (2) narrowing the
  glyph outline without also updating the `hmtx` advance width leaves
  stale trailing space from the old (wider) glyph, producing a visible
  extra gap after every digit — set each patched glyph's advance width
  explicitly (`font['hmtx'].metrics[name] = (advance, lsb)` via
  `fontTools`) to match the new outline width, don't just leave the
  original font's per-glyph advances in place. (3) A third, subtler one:
  putting *all* of a glyph's advance-width padding on the right side (left
  side bearing 0) leaves centered text (`GTextAlignmentCenter`) rendering
  visibly left-of-center, since the string's ink cluster sits left-biased
  within its own advance-width box — this doesn't show up by eyeballing a
  single digit, only by measuring a centered multi-character string's
  actual pixel bounding box against the true center. Found because it threw
  off `draw_narrow_badge`'s left/right gap symmetry (the badge math itself
  was already correctly mirror-symmetric — the *time block* was silently
  off-center). Fix: split the advance-width padding evenly, i.e.
  `lsb = (advance - glyph_width) / 2`, not `lsb = 0`.
- **A digit redesign like this is genuinely hard to get right by guessing
  or from memory of a reference image — iterate with the user directly.**
  Repeated attempts to match a reference face's digit shapes from
  description/memory alone (a slashed zero's exact fold, then a full
  dot-matrix approach, then guessed 5x7 patterns for 2/9) each needed
  correction. What worked: publishing an Artifact with a live, clickable
  5x7 grid editor (plain HTML/JS, cells toggle on/off, live pattern-string
  output) so the user could match their own reference exactly and paste
  the resulting row patterns back — turned repeated guessing into one
  round of direct input. Also worth remembering: the `Read` tool renders
  an image to the assistant, not to the user's screen — sharing an actual
  visual with the user requires publishing it (e.g. via Artifact), not
  just reading it.
- **`@rebble/clay`'s `select` component always sends its value as a plain
  string** (confirmed in `node_modules/@rebble/clay/README.md`), unlike
  `slider`/numeric `input` — never coerced to a number, regardless of
  whether the option values look numeric (e.g. `"1"`). Read it on the watch
  via `tuple->value->cstring` (+ `atoi()` if it needs to become an enum/int),
  not `->value->int32` — the latter reads garbage since the tuple's actual
  type is a C-string, not an int32.
- **Splitting a symmetric quantity into two independently-rounded halves
  can silently break the symmetry, even when the underlying math is
  exactly mirror-symmetric.** `draw_narrow_badge`'s horizontal position
  (`pixel-round`'s left/right complication badges) was computed as
  `time_block_edge = center ± A` and `safe_edge = center ± B`, each stored
  as its own `int16_t`, then `column_center_x = (time_block_edge +
  safe_edge) / 2`. Algebraically this reduces to `center ± (A+B)/2` on both
  sides — perfectly symmetric — but when `(A+B)` is odd, `(A+B)/2` has a
  `.5` remainder, and C's integer division always truncates *toward zero*.
  Toward zero means *away* from center on the below-center side but
  *toward* center on the above-center side, so the two sides end up 1px
  off from each other even though the formula "looks" symmetric — a user
  visually caught this as an uneven gap around the time digits when the
  bug was still just 1px, small enough that it read as plausible rounding
  noise rather than an actual defect (don't reach for "that's just
  unavoidable rounding" as an excuse to stop looking — verify it's actually
  unavoidable first). Fix: compute the offset from center as a **single**
  magnitude in one division (`column_offset = (A + B) / 2`), then apply it
  with `center + column_offset` / `center - column_offset` — the same
  rounded magnitude is used on both sides, so truncation can't disagree
  with itself. The same anti-pattern showed up a second time in the same
  function: a box's left edge computed as `center - width/2 - padding`
  while its total width was computed as `width + 2*padding` — those only
  agree when `width` is even; for odd `width` the two expressions imply
  different box centers. General rule for any left/right-mirrored layout:
  derive a half-width/offset magnitude once, then build both sides from
  that single value (`center - half`, `center + half`) — never compute two
  full expressions independently and hope their roundings match.
- **Patching a grid-based glyph set doesn't stop at the glyphs that changed
  shape — check glyphs whose *sizing* was implicitly tied to the old
  design.** After redrawing `pixel-round`'s digits (5x7 grid, 420-unit
  advance) and then all 26 uppercase letters the same way, the untouched
  stock `space` glyph (advance 600, sized for the font's original ~500-wide
  letter design) suddenly read as visibly oversized next to the new
  420-wide letters — caught by the user looking at the date row (`"JUL
  30"`) once letters existed to compare it against; wasn't visible with
  digits alone since dates/times don't contain spaces. Fix: rescale `space`
  proportionally to the new glyph advance (`hmtx.metrics['space'] =
  (420, 0)`), same `fontTools` pattern as the redrawn glyphs. General
  lesson: after a grid/advance-width redesign, grep `hmtx` for any
  *unpatched* glyph whose width was set relative to the old design
  (whitespace, punctuation) rather than assuming only the glyphs you
  intentionally redrew need checking.
- **Cells that touch only corner-to-corner (a diagonal, "bishop's move"
  pattern) are not the same failure mode as fully isolated cells, even
  though both look identical in a static grid-pattern preview.** Redrawing
  letters with true diagonal strokes (`K`, `M`, `Q`, `V`, `W`, `X`, `Z`) in
  the same solid-grid style as the digits necessarily produces "on" cells
  that share only a corner with their diagonal neighbor, not a full edge —
  structurally similar to the isolated-dot/`%`-glyph checkerboard bug
  above, so this was worth re-verifying rather than assuming it was fine.
  Confirmed via a temporary on-device test string at 14px (the smallest
  size actually used, added to `canvas_update_proc` behind a comment
  marking it TEMP, then reverted before committing) that corner-touching
  cells render cleanly with no checkerboard artifacts — unlike the fully-
  isolated case, they still share a vertex, which is apparently enough for
  Pebble's rasterizer. Don't assume a Pillow preview alone confirms this
  (per the earlier dot-matrix gotcha, Pillow understates severity at small
  sizes) — a quick on-device screenshot is cheap insurance before trusting
  a diagonal glyph shape at the smallest font size it'll actually render
  at.
- **Pebble's font resource pipeline rasterizes with FreeType's monochrome
  hinting target (`FT_LOAD_MONOCHROME | FT_LOAD_TARGET_MONO`,
  `sdk-core/pebble/common/tools/font/fontgen.py`), not the antialiased
  path a Pillow preview uses — and for a custom `fontTools`-authored font
  with no real hint program, this target can make FreeType's autohinter
  snap glyph advances to a size-specific value wildly different from the
  font's own `hmtx`.** After the digit and alphabet grid redesigns above,
  the user flagged real, visible extra spacing between letters in the date
  row (`"JUL 30"`) — measuring on-device screenshots (pixel-column
  projection via Pillow/numpy, not eyeballing) showed a consistent **+6px**
  gap beyond what the glyphs' `hmtx` advance should produce, but *only* at
  `pixelHeight` 32 and 24 (`FONT_VISITOR_TT1_32`/`_24`) — the 14px badge
  font and 112px time font were unaffected. Root-caused by calling
  FreeType directly (`freetype-py`, same flags as `fontgen.py`) at each
  pixel size: at the broken sizes, nearly every patched glyph — regardless
  of its actual design width (`J`, `M`, `0`, `space`, ...) — snaps to the
  *same* rounded advance (19px @ 32, 14px @ 24), while a Pillow render or
  FreeType's default (non-mono) load target reproduces the intended
  `hmtx`-scaled value exactly. This is FreeType's autohinter reacting to
  our synthetic square-cell outlines (uniform stem width across every
  glyph, no typical serif/x-height structure), not a `prep`/`cvt`
  single-width table in the font — confirmed by stripping `fpgm`/`prep`
  and every glyph's hint program entirely (`fontTools`, empty
  `ttProgram.Program()`) and finding the exact same broken values, so
  there's no font-internal hinting table to patch out. One glyph (`1`,
  much narrower ink than the rest) hinted in the *opposite* direction
  (smaller, not larger) in an isolated `freetype-py` probe — worth noting
  if this regresses, but it did **not** show up as a visible problem
  on-device (a `"JUL 11"` screenshot — the worst case, two `1`s back to
  back — rendered with the same clean, uniform gap as everything else, so
  trust the on-device screenshot over an isolated per-glyph FreeType
  probe if the two disagree). **Fix:** Pebble's font resource JSON
  supports a per-resource `"trackingAdjust"` integer field (read by
  `resource_generator_font.py`, added to every glyph's already-hinted
  advance) — set `"trackingAdjust": -6` on `FONT_VISITOR_TT1_32` and `-4`
  on `FONT_VISITOR_TT1_24` in `package.json` (values derived from the
  measured delta at each size) to cancel the autohint inflation exactly.
  Confirmed via pixel-column measurement post-fix: gap dropped from 8px to
  the intended 2px at 32px, matching the 1-grid-cell spacing convention
  used everywhere else in this font. **If any glyph set in this font gets
  redrawn again, or a new pixelHeight is added, re-measure with this same
  method** (`freetype-py`, `FT_LOAD_MONOCHROME | FT_LOAD_TARGET_MONO` vs.
  default load, at the actual pixel size) rather than assuming Pillow's
  antialiased preview or the raw `hmtx` values predict on-device spacing —
  they didn't, at exactly the sizes this watchface's date row uses.
- **Not every pixel size hits the mono-hinting bug above — probing a range
  with `freetype-py` first found several genuinely clean sizes.** When
  asked to bump the complications' badge font (14px → something larger),
  checking candidate sizes 15–22px the same way as the gotcha above found
  most of them *also* mismatched between mono and default load targets
  (with inconsistent, sometimes glyph-dependent sign/magnitude — not a
  clean single `trackingAdjust` fix), but 18px, 20px, and 22px came back
  with zero mismatches across the full glyph set actually used. Picked
  18px (a real but modest boost) instead of reaching for a
  `trackingAdjust` workaround at a broken size — cheaper and exact rather
  than approximated. **Before adding any new font resource at a new
  `pixelHeight`, probe it first** (loop candidate sizes through
  `freetype-py` with both `FT_LOAD_MONOCHROME | FT_LOAD_TARGET_MONO` and
  the default target, diff the two) and prefer a clean size if one exists
  nearby, before reaching for `trackingAdjust`.
- **Verifying a badge-content growth (bigger font, longer string, etc.)
  doesn't need `pebble send-app-message`/phone-side settings sync if
  those aren't landing reliably in the emulator — hardcode the test value
  at the C source instead, exactly like the diagonal-letter verification
  above.** Tried `pebble send-app-message --string`/`--int` (with real
  message-key IDs read from `build/src/message_keys.auto.c`, not guessed)
  to stress-test the bumped 18px badge font with worst-case values
  (`leftSlotType`/`bottomSlotType` = battery, `weatherTemp` = -15) — the
  values never visibly took effect on-screen, seemingly because pkjs
  re-syncs its own persisted Clay settings to the watch shortly after
  launch and raced/overwrote the injected message. Switched to directly
  editing the relevant static default (`s_weather_temp`) and, when even
  that got overwritten by the same sync race, hardcoding the formatted
  string directly in `draw_weather_badge` — both reverted before
  committing, confirmed via `git diff` showing a clean, minimal diff with
  no leftover test code. Faster and more reliable than debugging why the
  injected AppMessage wasn't landing.

- **A purpose-built font (`fontTools.fontBuilder.FontBuilder`, not a
  patched stock file) needs its `unitsPerEm` chosen deliberately, and the
  choice has real, non-obvious consequences beyond glyph size.**
  `pixel-round` replaced its patched-`VisitorTT1.ttf` approach with a
  from-scratch `PixelRound.ttf` (`scripts/build_font.py`) containing only
  the 39 glyphs the app actually draws — 8.5KB vs. the original's 32.5KB
  for 227 mostly-unused glyphs (`glyf`+`hdmx`, which scale with glyph
  count, were 87% of that file). Two design choices made here have effects
  that reach well beyond the font file itself:
  - **`unitsPerEm = 490` (`7 rows × 70 units/cell`), with the glyph grid
    filling the *entire* em (no reserved headroom above/below).** This
    makes a `package.json` font resource's `pixelHeight` equal the actual
    rendered glyph height in pixels, exactly — no more guessing a scale
    factor (the old font only used ~49% of its `1000`-unit em, so
    `pixelHeight: 112` actually rendered ~55px tall; see the git history
    on this file for that whole confusing back-and-forth). The tradeoff:
    **every `pixelHeight` used must be a multiple of 7**, or a cell's
    physical size (`pixelHeight / 7`) lands on a fractional pixel. Each
    "on" grid cell is its own independent rectangle contour (not merged
    into one polygon per glyph), so two adjacent same-row "on" cells rely
    on the rasterizer rounding their shared edge identically — at a
    fractional cell size it doesn't always: this app's date row briefly
    used `pixelHeight: 16` (cell `≈2.29px`) and the digit `1`'s 3-cell-wide
    flag rendered as `####` + a **stray 1px gap** + `##`, splitting one
    intended solid bar into two disconnected pieces. Switching to
    `pixelHeight: 14` (cell `= 2px` exactly, also `2×7`) fixed it
    immediately — confirmed by re-scanning the raw pixel rows, not just
    eyeballing a screenshot. Before adding any new `pixelHeight`, check
    `pixelHeight % 7 == 0` first; if it must be something else, verify with
    a raw pixel scan (`arr[y, x0:x1]` printed as `#`/`.`, not a resized
    crop, which can visually mask a 1px gap) that no multi-cell run in an
    actual rendered glyph has an unexpected internal gap.
  - **`ascent = pixelHeight`, `descent = 0` means `graphics_draw_text`
    renders ink starting at *exactly* the given `GRect`'s top edge**, with
    no implicit vertical centering or margin. The old stock font's mostly-
    unused em (headroom above and below the ~49%-tall glyph) had been
    accidentally providing exactly that margin, and every hardcoded Y
    position in `main.c` had been empirically calibrated around it without
    that being obvious from the code. Swapping fonts made the date row
    disappear entirely — not corrupted, just fully painted over, because
    the time digits (drawn after the date, per `canvas_update_proc`'s call
    order) now started at the very top of their much-taller `GRect` instead
    of somewhere lower, extending down over the date row's box. Any box
    taller than its text no longer "centers" the text within it with this
    font; every Y position needs to be computed as direct top-of-ink
    placement (`content_top + gap`, not "somewhere in a tall box and hope
    it centers"). This also broke icon/text vertical alignment in
    `draw_wide_row` (bottom slot: icon beside value) — fixed with an
    explicit `row_top + (icon_size - text_size.h) / 2`, since the old
    font's implicit centering had been doing this by accident. Note
    `draw_narrow_badge` (icon *above* value, not beside) didn't need this
    fix — stacking top-to-bottom already matches top-anchored rendering;
    only side-by-side vertical alignment was affected.
- **gabbro's actual display is 260×260, not 180×180** — confirmed via
  `pebble_sdk_platform.pebble_platforms['gabbro']`
  (`PBL_DISPLAY_WIDTH`/`_HEIGHT`), not assumed from "Pebble Round" naming
  or memory. Recomputing `TIME_ROW1_TOP`/`TIME_ROW2_TOP`/`DATE_ROW_TOP` for
  the new top-anchored font (above) used the wrong assumed height (180) on
  the first pass — the numbers still *looked* plausible in a screenshot
  (nothing overlapped or clipped), but the time block centered on `y=90`
  instead of the real `area.center_y` (`260/2=130`), 40px off from where
  the left/right badges (which read `bounds.size.h` correctly at runtime
  via `SafeArea`) were actually centered — a real "time doesn't look
  vertically centered" bug that only showed up as a subtle mismatch
  against the badges, not an obvious rendering error. **Check the actual
  platform dimensions in the SDK before hand-deriving any layout constant
  from a screen size** — don't assume a platform's colloquial name (Round,
  Rect, etc.) implies a specific resolution.
- **`graphics_text_layout_get_content_size` understates the width actually
  needed to render a 5+ character string with `PixelRound.ttf`, and a
  `GRect` sized tightly to that measured width makes `graphics_draw_text`
  silently drop the string's *leading* character.** Found while making
  `pixel-round`'s left/right badges share one bracket width (a user
  request: "the side complications should be the same width") — the
  worst-case stress string `"-15°C"` (weather, Fahrenheit-off default)
  rendered as `"15°C"`, missing the `-`. Root-caused via extensive
  elimination, in order: (1) box touching the exact screen edge — ruled
  out, still broke with a 5px margin; (2) `GTextAlignmentCenter` — ruled
  out, switching to `GTextAlignmentLeft` with a box sized to exactly
  `text_size.w` didn't help; (3) plain ASCII of the same length
  (`"AB15C"`) in an identically-tight box *also* dropped its leading
  character — this was the actual breakthrough, proving the bug wasn't
  about the degree sign, UTF-8, or centering math at all, just about box
  width being too close to the (understated) measured value for longer
  strings. Padding the box generously (measured width + 40px, confirmed
  working) fixed `"AB15C"` completely. Verify any fix like this the same
  way: confirm the *exact byte content* reaching `graphics_draw_text` is
  correct first (`APP_LOG` the raw bytes) before assuming the rendering
  call itself is misbehaving — several earlier, wrong theories in this
  investigation would have been caught sooner by checking that first.
- **`graphics_draw_text` silently drops a string's leading character
  whenever it contains this font's `°` (degree) glyph specifically — a
  second, separate bug from the one above, discovered because fixing the
  first one (generous box padding) didn't fix `"-15°C"`.** Tried and
  confirmed unhelpful, in order: wider box (fixed the ASCII case, not
  this one), `GTextAlignmentLeft` instead of `Center`, doubling the
  padding again, and forcing the glyph's TrueType bounding box to span the
  full `0..unitsPerEm` range like every other glyph (via a 1×1-unit
  invisible anchor square in `scripts/build_font.py` — a real, if
  ultimately insufficient, difference: the degree glyph's ink only
  occupies the grid's top 3 rows, giving it a shorter bounding box than
  any other glyph). None of it fixed this specific glyph. Resolved by
  removing `°` from the font and the weather display entirely — same
  treatment this codebase already gives the stock font's buggy `%` glyph
  (bare number for Celsius, already the implicit default; `<N>F` for
  Fahrenheit) — rather than continuing to chase a Pebble-internal
  rendering bug with no more diagnostic leverage available from
  application code. If a future watchface genuinely needs a degree symbol
  with this font/pipeline, expect to hit this again; a manually-drawn
  circle (`graphics_draw_circle`) instead of a font glyph is the untried
  next option.
- **The QEMU emulator's own SDL display window can freeze on a stale frame
  across repeated `pebble install`s, even though the emulator process and
  its actual framebuffer are current.** Noticed while showing a user a
  live theme-color change on `pixel-round` (issue #28): `pebble install
  --emulator emery` followed by `pebble screenshot` correctly reflected
  the new build every time, but the long-running SDL window the user had
  open kept showing an old frame — confirmed via `ps aux | grep qemu` that
  it was the *same* `qemu-pebble` process the whole time (one process per
  platform, reused across installs), not a second stray instance the
  screenshot was hitting instead. Clicking/dragging the window didn't
  force a repaint. Fix: `pebble kill` (kills all running emulator
  processes) followed by a fresh `pebble install --emulator <platform>` —
  this spawns a brand-new SDL window that renders correctly from the
  start. If a user reports "I don't see the change" after an install but
  a fresh `pebble screenshot` looks right, suspect this before suspecting
  the build.

## Pebble Alloy / Moddable SDK gotchas (historical — only applies if a future watchface uses Alloy)

The notes below were hard-won debugging `pixel-round`'s original Alloy
implementation. They no longer apply once it's migrated, but are kept in
case a future watchface deliberately chooses Alloy/Moddable over the
classic SDK default above (e.g. for its Poco 2D-rendering primitives).

- On this gabbro/Alloy build, `pebble/message`'s `new Message({ keys: [...] })` crashes the whole app at native level (bypasses `try`/`catch`, hangs the emulator) if a plain JS object literal with matching property names exists anywhere in the module, _or_ if the settings store is wrapped in a closure-based factory (`get`/`update`/`onChange` pattern) around a `Map` — even with no naming collision. The only combination confirmed safe: store settings as a bare top-level `Map`, mutated directly (`.set()`) inside `onReadable`, with no wrapping factory function.
- The trigger above is specifically an in-scope identifier's name matching a `Message` `keys` entry — this applies to _any_ object literal in the module (e.g. a wire-key-to-internal-key lookup table), not just the settings store itself; keep internal names distinct from the wire `messageKey`s, and use a `Map` for any such lookup table too. `localStorage` is fine as a storage choice as long as its property names don't collide; see [docs/clay-config.md](docs/clay-config.md).
- Adding a Clay-based settings config to a watchface (dependency, schema, message keys, pkjs/embeddedjs wiring) follows a set pattern — see [docs/clay-config.md](docs/clay-config.md).
- A watchface with a Clay config needs `"capabilities": ["configurable"]` in `package.json`'s `pebble` block or the Settings entry won't show up.
- Need network data in a watchface (e.g. weather)? See [docs/networking.md](docs/networking.md) — **prefer fetching on the phone side (pkjs) and pushing only the small result to the watch via `Message`**, not calling `fetch()`/`Location` directly in embeddedjs. `pixel-round`'s weather feature (issue #3) confirmed via extensive bisection that `Location` + `fetch()` running *on the watch* reliably blows the XS heap ceiling below, no matter how leanly it's written (tried: dropping `URL`/`URLSearchParams`, dropping a separate provider module, a fixed vs. configurable refresh cadence, packing the result to avoid an object literal, a string lookup table instead of an if-chain — none of it was enough). Moving the whole fetch/parse/icon-mapping pipeline to `src/pkjs/*.js` and sending only 1-2 integers over `Message` (same channel as Clay settings) was the only fix; prefer Open-Meteo over OpenWeatherMap since it needs no API key.
- Want a real (non-hand-rolled) pixel font instead of a hand-authored glyph grid? See [docs/bitmap-fonts.md](docs/bitmap-fonts.md) for the `commodetto`/manifest-resource pattern — `pixel-round` uses this for time/date.
- This project's embeddedjs code is already right up against the XS JS heap ceiling: adding even one small unused top-level binding (a `const`, not just a function — confirmed both trigger it) to an already-imported module reliably causes a silent `xsPlatform.c fxAbort memory full` at startup — manifests identically to the Message/object-literal crash above (`pebble install` succeeds, `pebble screenshot` then hangs/times out). Root cause: Pebble's own platform manifest (`.../sdk-core/.../devices/pebble/manifest.json`) sets `creation.heap.initial: 512` with **no `incremental` key**, unlike Moddable's own documented default (`manifest_base.json` ships `incremental: 64`), so the heap can't grow at runtime — and our code already consumes essentially all 512 slots. Overriding `creation.heap` in the project's own `src/embeddedjs/manifest.json` has **no effect** — confirmed by testing values up to 8x default — because Pebble builds embeddedjs as a compiled MOD (`mc.xsa`) injected into the native Pebble app, and that path ignores the JS manifest's `creation` key entirely. The real lever is native: `src/c/mdbl.c`'s `main()` calls `moddable_createMachine(NULL)` for release builds, and `NULL` means "use the fixed default." `pebble.h` documents a `ModdableCreationRecord` (fields: `stack`, `slot` heap bytes, `chunk` bytes, `flags`, `fxBuildFFI`) you're meant to pass instead — but naively setting `slot`/`chunk` to a larger value (tried 16384 each) gets rejected outright at startup with `moddable.c:79> invalid ModdableCreationRecord` (a fast, clean failure — app just sits on the launcher, doesn't hang), so there's an undocumented valid range/constraint on those fields that hasn't been worked out yet. **Until that's cracked, the only confirmed-safe fix is to keep the embeddedjs module set lean**: prefer inlining small one-off expressions at the call site over adding new top-level exported bindings. If code really needs to grow, verify with `pebble kill && pebble wipe && pebble install --emulator gabbro && pebble screenshot --emulator gabbro <file>` (use `pebble logs --emulator gabbro` to see `fxAbort memory full` vs. `invalid ModdableCreationRecord` vs. a real crash) before assuming a logic bug — and note that `pebble build`'s incremental waf cache can silently skip recompiling `src/c/*.c` after an edit, so run `pebble clean` first when testing native changes.
- Every `pebble build`/`pebble install` shells out to `npm install` (from whichever watchface directory `pebble` was invoked in — `pebble-tool` never passes `--no-save`/`--no-package-lock` itself), and npm's bundled `@npmcli/arborist` unconditionally rewrites root `yarn.lock` into classic Yarn v1 format as a side effect — unfixed upstream as of the latest npm ([npm/cli#5126](https://github.com/npm/cli/issues/5126)). The root `.npmrc` (`save=false` **and** `package-lock=false`) is the primary defense, confirmed against a real `pebble build` run. Both settings are required: arborist has two independent lockfile-save paths — an internal "hidden lockfile" save (`node_modules/.package-lock.json` bookkeeping) that ignores the `save` config entirely but is skipped by `package-lock=false`, and the normal end-of-install save gated by `save`. `save=false` alone leaves the first path free to still clobber `yarn.lock`. Only the **root** `.npmrc` counts — npm explicitly ignores a `.npmrc` placed inside a workspace member directory (e.g. `watchfaces/pixel-round/.npmrc`) and warns `ignoring workspace config`, even though `pebble build` runs npm from inside that member directory. A `yarn install`-installed pre-commit hook is the backstop in case this is ever bypassed — it blocks committing a corrupted `yarn.lock`; if it fires: `rm -f package-lock.json && yarn install`.

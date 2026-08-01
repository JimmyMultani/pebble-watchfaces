# Build & resource gotchas (classic SDK)

`package.json` resource declarations, the build cache, and Clay settings
wire format.

- **Bitmap resources need hard (binary) alpha, not antialiased/soft
  alpha.** A PNG with genuine antialiased edges (partial alpha values, or
  RGB that doesn't match the intended alpha 1:1) comes back visibly
  corrupted after Pebble's own PNG→pbl-png resource conversion — confirmed
  by rendering the raw converted bitmap against the source file (which
  looked fine via PIL/`sips`). Not a `memoryFormat` issue; explicitly
  setting `"8Bit"` didn't help. **Fix:** threshold every pixel to fully
  opaque (255,255,255,255) or fully transparent (0,0,0,0) before declaring
  it as a bitmap resource (hard cutoff at alpha ≥ 128, via Pillow). This
  bit `pixel-round`'s weather icon sprite, originally built for the
  Alloy/Moddable `commodetto`/RLE pipeline, which has different alpha
  expectations, and carried its antialiased edges over unchanged.
- **`package.json` `pebble` block changes need a `pebble clean` first, not
  just C source changes.** The waf incremental-build cache can silently
  skip recompiling `src/c/*.c` after an edit — this also applies to
  config-level changes, e.g. adding entries to `messageKeys` or
  `resources` without a `pebble clean` first can leave
  `build/include/message_keys.auto.h` stale (empty/outdated
  `MESSAGE_KEY_*` declarations) even though the `.c` definitions file
  regenerates correctly, producing `'MESSAGE_KEY_X' undeclared` compile
  errors that look like a config mistake.
- **`@rebble/clay`'s `select` component always sends its value as a plain
  string** (confirmed in `node_modules/@rebble/clay/README.md`), unlike
  `slider`/numeric `input` — never coerced to a number, regardless of
  whether the option values look numeric (e.g. `"1"`). Read it on the
  watch via `tuple->value->cstring` (+ `atoi()` if it needs to become an
  enum/int), not `->value->int32` — the latter reads garbage since the
  tuple's actual type is a C-string, not an int32.

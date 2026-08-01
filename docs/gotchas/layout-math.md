# Layout math gotchas (classic SDK)

Screen-geometry and positioning lessons from `pixel-round`'s complication
layout.

- **A 4-5 character value in a narrow corner-bracket badge
  (`draw_narrow_badge`) can visually overlap the time digits on `emery`**
  (rectangular, narrower safe-area than `gabbro`'s round one) even though
  the same string fits fine on `gabbro`. Root cause: the badge's
  horizontal center is the midpoint between the time block's edge and the
  safe-area edge, and on `emery` that gap is only ~27px — already almost
  fully consumed by the 24px icon alone. Clamping to the screen edge alone
  isn't sufficient — it just pushes the overlap onto the time digits
  instead. Fixes used: a dedicated smaller font (`FONT_VISITOR_TT1_14`)
  for narrow badges only, and encoding extra state (e.g. a charging
  indicator) as a second icon bitmap rather than growing the text, so a
  badge's value never exceeds its original width. If a badge's content
  ever needs to grow again, re-run a build → install → screenshot →
  pixel-scan check on `emery` specifically (the tighter platform) with
  real, not placeholder, data.
- **Splitting a symmetric quantity into two independently-rounded halves
  can silently break the symmetry, even when the underlying math is
  exactly mirror-symmetric.** `draw_narrow_badge`'s horizontal position
  was computed as `center_x = (time_block_edge + safe_edge) / 2`, which
  algebraically reduces to `center ± (A+B)/2` on both sides — but C's
  integer division truncates toward zero, so when `(A+B)` is odd, the two
  sides end up 1px off from each other despite the formula "looking"
  symmetric. This showed up as a visually uneven gap around the time
  digits, small enough to initially read as plausible rounding noise
  rather than an actual defect — don't reach for "that's just unavoidable
  rounding" as an excuse to stop looking; verify it's actually unavoidable
  first. **Fix:** derive the offset/half-width magnitude once
  (`column_offset = (A + B) / 2`), then apply it identically on both sides
  (`center + column_offset` / `center - column_offset`) — never compute
  two full expressions independently and hope their roundings agree. The
  same anti-pattern can hide in width math too: a box's left edge computed
  as `center - width/2 - padding` only agrees with a total width of
  `width + 2*padding` when `width` is even.
- **gabbro's actual display is 260×260, not 180×180** — confirmed via
  `pebble_sdk_platform.pebble_platforms['gabbro']`
  (`PBL_DISPLAY_WIDTH`/`_HEIGHT`), not assumed from "Pebble Round" naming
  or memory. Hand-deriving `TIME_ROW1_TOP`/`TIME_ROW2_TOP`/`DATE_ROW_TOP`
  from the wrong assumed height (180) produced numbers that still looked
  plausible in a screenshot (nothing overlapped or clipped) but were 40px
  off from the real vertical center — a subtle mismatch against the
  left/right badges (which read `bounds.size.h` correctly at runtime),
  not an obvious rendering error. Check the actual platform dimensions in
  the SDK before hand-deriving any layout constant from a screen size —
  don't assume a platform's colloquial name (Round, Rect, etc.) implies a
  specific resolution.

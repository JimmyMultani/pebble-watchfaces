# Emulator quirks (classic SDK)

QEMU/`pebble-tool` behavior that doesn't match what a feature actually
does on real hardware. Most entries were found on SDK 4.17 with
`pebble-tool` v5.0.39; the health and battery entries below were
re-verified on SDK 4.33.1 and 4.44 with `pebble-tool` v5.3.0 (identical
behavior on both SDKs), and changed since.

- **`pebble emu-steps <count>` works; `pebble emu-heart-rate <bpm>`
  doesn't.** Injected steps reach
  `health_service_sum_today(HealthMetricStepCount)` and fire
  `HealthEventMovementUpdate` within a few seconds — though a second
  injection shortly after a first may not fire the event until something
  re-reads the value (e.g. the minute tick). Injected heart rate never
  reaches `health_service_peek_current_value(HealthMetricHeartRateBPM)`,
  which stays `0` even after a minute tick. (On SDK 4.17 / `pebble-tool`
  5.0.39, steps stayed `0` too.) The bundled firmware does contain
  `activity_test_*` debug symbols, suggesting the real heart-rate test hook
  is a different, currently unwired mechanism. Capability declaration
  (`"health"` in `package.json`) also doesn't gate emulator-side
  accessibility — it stays `Available` even with the capability removed
  and a fresh wipe/reinstall, so permission-style gating isn't
  emulator-testable either (same as `"location"` for weather). Real
  heart-rate values should still work on physical hardware — when wiring
  a heart-rate feature, verify what you *can* here (capability compiles,
  accessibility check branches correctly, fallback path renders) and call
  out live-value display as unverified pending a real device.
- **`pebble emu-battery` propagates fully**: both `--percent N` and
  `--charging` reach `battery_state_service_peek()`, and
  `battery_state_service_subscribe()`'s handler fires within a few
  seconds, with no tick needed. (On SDK 4.17 / `pebble-tool` 5.0.39,
  `--charging` never reached `.is_charging` and the subscribed handler
  never fired, so only a polled `_peek()` saw `--percent` changes.)
- **QEMU's own SDL display window can freeze on a stale frame across
  repeated `pebble install`s, even though the emulator process and its
  actual framebuffer are current.** `pebble install --emulator emery`
  followed by `pebble screenshot` correctly reflected a new build every
  time, but a long-running SDL window kept showing an old frame —
  confirmed via `ps aux | grep qemu` that it was the same `qemu-pebble`
  process the whole time, not a second stray instance. Clicking/dragging
  the window doesn't force a repaint. **Fix:** `pebble kill` (kills all
  running emulator processes) followed by a fresh
  `pebble install --emulator <platform>` spawns a brand-new SDL window
  that renders correctly from the start. If a user reports "I don't see
  the change" after an install but a fresh `pebble screenshot` looks
  right, suspect this before suspecting the build.
- **To stress-test badge content growth (bigger font, longer string), it
  can be more reliable to hardcode the test value at the C source than to
  rely on `pebble send-app-message`/phone-side settings sync.** Injecting
  values via `pebble send-app-message --string`/`--int` (with real
  message-key IDs read from `build/src/message_keys.auto.c`) never
  visibly took effect on-screen — seemingly because pkjs re-syncs its own
  persisted Clay settings to the watch shortly after launch and
  raced/overwrote the injected message. Directly editing the relevant
  static default, or hardcoding the formatted string at the draw call
  (both reverted before committing — confirm via `git diff` that no test
  code is left behind), is faster and more reliable than debugging why the
  injected AppMessage isn't landing. Changing the static initializer alone
  isn't always enough, though: if the same value is also set from a live
  `AppMessage` inbox handler (e.g. weather updates that pkjs sends shortly
  after launch, independent of Clay settings sync), that handler
  overwrites the hardcoded default within a few seconds — pin the
  assignment inside the handler too (e.g. right after the real
  `dict_find`/tuple read) for the forced value to actually stick long
  enough to screenshot.
- **`pebble screenshot` and `pebble logs` reliably failed in this sandboxed
  dev environment** (`libpebble2.exceptions.TimeoutError` on the initial
  `WatchVersion` handshake, every retry, regardless of delay), while
  `pebble install --emulator <platform>` itself worked fine — ruling out a
  dead emulator process. A working fallback: macOS `screencapture` against
  the QEMU app's own window, with the focus-switch and the capture issued
  in a *single* `osascript` call (`tell ... to set frontmost`, `delay`,
  `do shell script "screencapture ..."`, all in one invocation) — splitting
  those across separate Bash calls let VS Code's terminal panel reclaim
  focus in between, silently capturing the wrong window instead of QEMU.
  Also fetch the QEMU window's `{position, size}` fresh before every
  capture (via the same `osascript` call, so it can't go stale) rather than
  reusing coordinates from an earlier screenshot — the window's size was
  observed changing between installs. Separately, a stale *partial*
  redraw (not just a fully frozen frame — see below) can survive even a
  `pebble kill` + reinstall cycle, visible as a genuinely corrupted glyph
  (part of one digit rendered, part left over from the previous frame);
  nudging the QEMU window's position by a few pixels and back (via
  `osascript`'s `set position of window 1`) forces SDL to fully repaint
  and is a quick way to confirm whether a suspicious render is real or a
  host-side display artifact before concluding the C code is at fault.

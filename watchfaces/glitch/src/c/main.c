#include <pebble.h>
#include <stdlib.h>

#include "weather_anim.h"

// Weather, steps, and heart icons are pebble-dev/iconography SVGs converted
// to PDC and drawn as GDrawCommandImage at their own native bounding box
// rather than scaled (see resources/images/THIRD_PARTY_NOTICES.md) -- heart
// is the one exception, briefly scaled up via
// gdraw_command_image_set_bounds_size() during its data-refresh pulse (see
// HEART_PULSE_STEP_COUNT and draw_icon_in_rect). The remaining still-bitmap
// icon slot (battery, below) happens to share the same 25x25 size, but for
// an unrelated reason (its own hand-drawn shell).
// Steps' actual source (Pebble_25x25_Activity.svg) is a non-square 24x17
// despite the "25x25" filename, so it renders top-left anchored inside this
// square with a few px of slack on the right/bottom rather than filling it
// exactly; confirmed acceptable on-device rather than adding separate
// width/height constants for one icon.
#define WEATHER_ICON_SIZE 25
#define STEPS_ICON_SIZE 25
// Hand-drawn, all sharing one 25x25 shell shape (originally traced from the
// charging icon's own battery body) -- see THIRD_PARTY_NOTICES.md and
// battery_icon_level_index. Plain and charging used to be sized separately
// (24x24 vs 25x25, a leftover from when the plain icons were a differently-
// shaped pebble-dev/iconography set) -- now the same size since they share
// one shell.
#define BATTERY_ICON_SIZE 25
#define BATTERY_ICON_LEVEL_COUNT 5
#define HEART_ICON_SIZE 25
// Hand-drawn thermometer in the same 25x25, 2px round-stroke style as the
// pebble-dev/iconography weather icons (that set has no thermometer).
#define FEELS_LIKE_ICON_SIZE 25
// pebble-dev/iconography's Pebble_25x25_Sunrise/Sunset.svg.
#define SUN_ICON_SIZE 25
// Hand-drawn: the Feels like thermometer beside an up and a down arrow.
#define HIGH_LOW_ICON_SIZE 25
#define SAFE_AREA_MARGIN 6
#define NO_TEMP_READING INT32_MIN
#define NO_STEPS_READING INT32_MIN
#define NO_HEART_RATE_READING INT32_MIN
// gabbro's real display (260x260) has more vertical room than emery's, so
// its time digits render at a dedicated larger size (FONT_PIXEL_ROUND_70,
// package.json) instead of sharing emery's 56px font. 70 is 10*7, staying
// on the PixelRound.ttf 7-row grid (see font-resource-pipeline.md gotcha on
// why non-multiples of 7 land glyph edges on fractional pixels), and keeps
// available_above/below (time_row1_top_for / minutes_bottom_for) at 56px on
// gabbro -- at or above emery's already-shipping 54px, so top/bottom
// complication badges don't get any tighter than the platform where that
// margin is already proven safe.
#ifdef PBL_PLATFORM_GABBRO
#define TIME_ROW_HEIGHT 70
#else
#define TIME_ROW_HEIGHT 56
#endif
#define TIME_ROW_GAP 8
// Minute (and, on the hour, hour) row "glitches" -- jitter, an occasional
// two-color offset double-draw, an occasional dropout, plus an independent
// scanline tear -- for a few redraws before settling on the correct value
// every tick. graphics_draw_text has no API for manipulating individual
// glyph pixels, so every effect here operates on the whole 2-character
// string at once rather than per-row; the browser mockup that prototyped
// this used its own bitmap glyphs specifically because that gave it
// per-row access this font/API pair doesn't have (see the Glitch
// gotcha docs on graphics_draw_text's other limits with this font).
//
// TIME_ANIM_STEP_COUNT counts timer *firings*, not total rendered frames --
// the very first glitchy frame piggybacks on tick_handler's own
// already-mandatory redraw for free (see start_time_animation), so 4
// firings buys 5 rendered frames (4 glitchy + the final clean settle) at
// the same real per-tick timer cost as the plain slide-down this replaced.
#define TIME_ANIM_STEP_COUNT 4
#define TIME_ANIM_INTERVAL_MS 55
#define GLITCH_JITTER_MAX_X 4
#define GLITCH_JITTER_MAX_Y 3
#define GLITCH_SPLIT_OFFSET 3
#define GLITCH_TEAR_HEIGHT_MIN 2
#define GLITCH_TEAR_HEIGHT_MAX 5
#define GLITCH_TEAR_CHANCE_PERCENT 40
// Heart-rate icon "pulse" -- a runtime scale swell via
// gdraw_command_image_set_bounds_size(), triggered whenever a fresh
// health_service reading differs from what's currently displayed (see
// update_heart_rate_data) rather than on every redraw regardless of
// whether anything changed. Same free-first-frame convention as
// TIME_ANIM_STEP_COUNT above. HEART_PULSE_INTERVAL_MS is the pulse's
// rhythm, not a timer period: the pulse has no timer of its own and is
// sampled by the shared frame timer (see heart_pulse_step_at, issue #151).
#define HEART_PULSE_STEP_COUNT 4
#define HEART_PULSE_INTERVAL_MS 70
// One timer drives both the minute glitch and the heart pulse (issue #151).
// They usually start on the same tick, and two timers with different
// periods never line up, so each one's frames cost their own full-window
// repaint (issue #75). Ticking at the glitch's own interval leaves the
// glitch exactly as it was.
#define ANIM_FRAME_INTERVAL_MS TIME_ANIM_INTERVAL_MS
#define DATE_ROW_HEIGHT 14
#define SLOT_TEXT_LEN 24
// Icon-to-text gap for any complication rendered as icon+text (Heart/Steps/
// Battery/Weather/Feels like/Sunrise -- see get_slot_content), shared
// across both orientations a complication can land in depending on slot
// assignment: narrow (left/right, icon stacked above text --
// draw_narrow_badge) and wide (top/bottom, icon beside text --
// draw_wide_row). Two separate values, not one, because the two layouts
// read differently at the same gap -- narrow's
// icon and text sit directly above/below each other, so it reads as
// cramped at a given gap well before wide's side-by-side arrangement does.
#define NARROW_BADGE_ICON_GAP 8
#define WIDE_ROW_ICON_GAP 6

// Which complication occupies each of the 4 slots (top/bottom/left/right),
// all independently user-selectable via Clay settings — see
// inbox_received_callback and get_slot_content.
typedef enum {
  SLOT_NONE = 0,
  SLOT_HEART = 1,
  SLOT_STEPS = 2,
  SLOT_BATTERY = 3,
  SLOT_DATE = 4,
  SLOT_WEATHER = 5,
  SLOT_FEELS_LIKE = 6,
  SLOT_SUNRISE_SUNSET = 7,
  SLOT_HIGH_LOW = 8,
} SlotType;

// Top/bottom have more horizontal room than vertical -- a 2-column icon+text
// row (see draw_wide_row). Left/right are the opposite -- a 2-row icon-above-
// text badge (see draw_narrow_badge). Every SlotType can be drawn in either
// layout except SLOT_DATE, which has no icon and gets its own text-only
// rendering in each layout (draw_wide_date_row / draw_narrow_date_badge).
typedef enum {
  ROW_POSITION_TOP,
  ROW_POSITION_BOTTOM,
} RowPosition;

// Time/date row positions are computed from the layer's actual bounds at
// draw time, not hardcoded per-platform -- a previous version hardcoded
// gabbro's height as 180 instead of its real 260 (PBL_DISPLAY_WIDTH/HEIGHT
// -- see CLAUDE.md), silently decentering the time block. Deriving from
// bounds.size.h directly removes that whole class of mistake. PixelRound.ttf
// fills its entire em with glyph ink (ascent == pixelHeight, descent == 0,
// see CLAUDE.md), so graphics_draw_text renders ink starting at *exactly*
// the GRect's top edge -- there's no implicit margin to lean on, so every
// row's top must be computed explicitly rather than assumed to "center
// itself" in an oversized box.
//
// The time block (2 rows + TIME_ROW_GAP between them) is centered on the
// layer's vertical center, matching the left/right badges (independently
// centered on the same point -- see SafeArea/draw_narrow_badge). The date
// row is centered in the space between the top edge and the top of the
// hour row; the bottom slot row is centered between the bottom of the
// minute row and the bottom edge (see draw_wide_row).
static int16_t time_row1_top_for(GRect bounds) {
  int16_t time_block_height = 2 * TIME_ROW_HEIGHT + TIME_ROW_GAP;
  return bounds.size.h / 2 - time_block_height / 2;
}

static Window *s_main_window;
static Layer *s_canvas_layer;
static GFont s_time_font;
// s_badge_font backs every piece of non-time text on the face -- narrow/wide
// slot values, and (per SLOT_DATE) the date row/lines -- all at pixelHeight
// 14. It used to be split into two GFont handles (s_date_font/s_badge_font)
// loading the exact same font resource; consolidated since Date now renders
// through the same badge code paths as every other slot.
static GFont s_badge_font;
// Weather, steps, and heart icons are vector (GDrawCommandImage, loaded from
// .pdc resources) rather than GBitmap like the remaining one -- see
// retint_icons and get_slot_content. s_weather_icon_images is indexed by the
// same 0-7 code weather.js sends over AppMessage (s_weather_icon_index).
static GDrawCommandImage *s_weather_icon_images[WEATHER_ICON_COUNT];
static GDrawCommandImage *s_steps_icon_image;
static GDrawCommandImage *s_heart_icon_image;
static GDrawCommandImage *s_feels_like_icon_image;
static GDrawCommandImage *s_sunrise_icon_image;
static GDrawCommandImage *s_sunset_icon_image;
static GDrawCommandImage *s_high_low_icon_image;
// Indexed by battery_icon_level_index(s_battery_percent), not directly by
// percent -- see BATTERY_ICON_LEVELS. Charging has no per-level set of its
// own (single hand-drawn icon, same regardless of percent).
static GBitmap *s_battery_icon_bitmaps[BATTERY_ICON_LEVEL_COUNT];
static GBitmap *s_battery_icon_charging_bitmap;

// Keys for persisting the settings below to the watch's own storage, so
// they survive an app relaunch (leaving to the menu/another app and coming
// back) without depending on the phone resending them over AppMessage --
// see inbox_received_callback (which persist_write_*s each one right after
// applying it) and load_persisted_settings (which restores them in init()).
// One key per setting below, values arbitrary but stable.
enum {
  PERSIST_KEY_TOP_SLOT = 1,
  PERSIST_KEY_BOTTOM_SLOT,
  PERSIST_KEY_LEFT_SLOT,
  PERSIST_KEY_RIGHT_SLOT,
  PERSIST_KEY_USE_FAHRENHEIT,
  PERSIST_KEY_USE_24H_TIME,
  PERSIST_KEY_ANIMATIONS_ENABLED,
  PERSIST_KEY_COLOR_BACKGROUND,
  PERSIST_KEY_COLOR_TEXT,
  PERSIST_KEY_COLOR_ACCENT,
  // Last weather reading received (not a setting) -- see
  // WEATHER_CACHE_MAX_AGE_S and weather_cache_is_fresh.
  PERSIST_KEY_WEATHER_TEMP,
  PERSIST_KEY_WEATHER_ICON,
  PERSIST_KEY_WEATHER_FETCHED_AT,
  PERSIST_KEY_WEATHER_FAHRENHEIT,
  PERSIST_KEY_PAUSE_ANIMATIONS_ASLEEP,
  // Appended (not grouped with the other weather keys above) so existing
  // keys keep their values across upgrades.
  PERSIST_KEY_WEATHER_FEELS_LIKE,
  PERSIST_KEY_SUNRISE_NEXT,
  PERSIST_KEY_SUNSET_NEXT,
  PERSIST_KEY_WEATHER_HIGH,
  PERSIST_KEY_WEATHER_LOW,
};

// How long a persisted weather reading counts as fresh enough to skip the
// launch-time request_weather_update(). Without this, every face relaunch
// (back from the menu or another app) re-ran geolocation + HTTP on the
// phone and woke the radio for the reply. Must match FRESH_WINDOW_MS in
// src/pkjs/weather.js. The hourly poll in tick_handler is unaffected.
#define WEATHER_CACHE_MAX_AGE_S (30 * 60)

static SlotType s_top_slot = SLOT_DATE;
static SlotType s_bottom_slot = SLOT_BATTERY;
static SlotType s_left_slot = SLOT_HEART;
static SlotType s_right_slot = SLOT_WEATHER;
static bool s_use_fahrenheit = false;
// true = 24-hour ("military") time, the shipped default; false = 12-hour
// (no AM/PM indicator).
static bool s_use_24h_time = true;
// Background/text/accent are user-configurable via Clay (see custom-clay.js
// for the Dark/Light preset picker); accent only ever highlights the hour
// row (see draw_time), everything else -- date, minutes, badge icons/text,
// corner brackets -- uses the text color. Defaults here match this repo's
// shipped Dark preset and are overridden by load_persisted_settings (if a
// prior save exists) or inbox_received_callback (once Clay sends real
// values), same as the other settings below.
static GColor s_color_background;
static GColor s_color_text;
static GColor s_color_accent;
static int32_t s_weather_temp = NO_TEMP_READING;
// Open-Meteo's apparent_temperature, delivered alongside s_weather_temp in
// the same reply and in the same unit.
static int32_t s_weather_feels_like = NO_TEMP_READING;
// Next sunrise/sunset as of the last weather reply (UTC unix seconds, 0 if
// Open-Meteo had none), from the same reply as s_weather_temp. Two values
// are enough between hourly refreshes: once the sooner one passes, the
// other is still ahead -- see get_sun_content.
static time_t s_next_sunrise = 0;
static time_t s_next_sunset = 0;
// Whether any sunrise/sunset reading has arrived yet (even a 0 one) --
// see weather_cache_is_fresh.
static bool s_sun_times_received = false;
// Today's forecast high/low (location's own day), same reply and unit as
// s_weather_temp.
static int32_t s_weather_high = NO_TEMP_READING;
static int32_t s_weather_low = NO_TEMP_READING;
static int s_weather_icon_index = 0;
// When s_weather_temp was received, and which unit it's in -- 0 / false
// until a reading arrives or is restored by load_persisted_settings.
static time_t s_weather_fetched_at = 0;
static bool s_weather_is_fahrenheit = false;
static int32_t s_steps_count = NO_STEPS_READING;
static int32_t s_heart_rate_bpm = NO_HEART_RATE_READING;
static uint8_t s_battery_percent = 100;
static bool s_battery_charging = false;
// -1 = at rest (draw_time draws normally); 0..TIME_ANIM_STEP_COUNT-1 = mid-
// glitch; reset to -1 the instant the settle frame (step ==
// TIME_ANIM_STEP_COUNT) has been drawn -- see anim_frame_timer_callback.
// Gated behind s_animations_enabled: start_time_animation checks it before
// ever setting either away from -1, and inbox_received_callback forces both
// back to -1 (and cancels any in-flight timer) the moment the setting is
// switched off, so a glitch can't get stuck mid-animation on the display.
static int s_hours_glitch_step = -1;
static int s_minutes_glitch_step = -1;
// Shared by the glitch and the heart pulse -- see ANIM_FRAME_INTERVAL_MS.
// Runs only while at least one of them is mid-animation.
static AppTimer *s_anim_frame_timer = NULL;
static bool s_animations_enabled = true;
// When on (the default), animations are skipped while the watch reports the
// wearer asleep -- nobody sees them, and every animation frame is a
// full-window repaint (issue #75). See animations_active.
static bool s_pause_animations_asleep = true;
// -1 = at rest (draw_icon_in_rect draws the heart icon at its native size);
// 0..HEART_PULSE_STEP_COUNT-1 = mid-pulse, indexing
// HEART_PULSE_SCALE_PERCENT. Same disable/reset handling as the glitch
// steps above -- see inbox_received_callback.
static int s_heart_pulse_step = -1;
// When the running pulse started, in ms (see now_ms). Meaningless while
// s_heart_pulse_step < 0.
static int64_t s_heart_pulse_started_ms = 0;
// Suppresses the pulse on the very first heart-rate reading after launch --
// there's no prior displayed value to have "changed" from yet. See
// update_heart_rate_data.
static bool s_heart_rate_initialized = false;

// -1 = at rest (whichever weather icon is currently drawn leaves all its
// animated geometry at native resting state); 0..step_count-1 = mid-
// animation, indexing that icon's own percent/state table (e.g.
// WEATHER_RAY_GROW_PERCENT, weather_light_rain_drop_state). Shared by all
// 8 weather-icon animations rather than one step per icon: only one of the
// 8 can legitimately be running at a time (start_weather_animation calls
// cancel_all_weather_anim_timers first, matching inbox_received_callback's
// icon dispatch, which only ever starts one animation per incoming
// update), so a per-icon draw function is only ever called while this step
// belongs to that same icon.
static int s_weather_anim_step = -1;
// Which WEATHER_ICON_INDEX_* the running (or just-finished) animation
// belongs to -- selects the row of WEATHER_ANIM_STEP_COUNT/
// WEATHER_ANIM_INTERVAL_MS to use in weather_anim_timer_callback. Stale/
// meaningless whenever s_weather_anim_step < 0.
static int s_weather_anim_icon_index = -1;
static AppTimer *s_weather_anim_timer = NULL;

static const char *MONTH_ABBR[] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC",
};

// ============================================================================
// Round-safe area math — ported from the pre-migration Alloy roundSafeArea.js
// ============================================================================

typedef struct {
  int16_t center_x;
  int16_t center_y;
  int16_t safe_radius;
} SafeArea;

static SafeArea safe_area_for(GRect bounds) {
  int16_t half_min = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2;
  SafeArea area = {
    .center_x = bounds.size.w / 2,
    .center_y = bounds.size.h / 2,
    .safe_radius = half_min - SAFE_AREA_MARGIN,
  };
  return area;
}

// ============================================================================
// Drawing helpers
// ============================================================================

// A slot's icon is either a GBitmap (battery) or a GDrawCommandImage
// (weather/steps/heart -- see s_weather_icon_images). Exactly one of the two
// pointers is non-NULL; draw_icon_in_rect dispatches on that rather than
// carrying a separate enum tag.
typedef struct {
  GBitmap *bitmap;
  GDrawCommandImage *pdc;
} Icon;

// Percent-of-native size for each pulse step (0 == the free first frame,
// piggybacked on the data-refresh's own redraw; HEART_PULSE_STEP_COUNT-1 ==
// the last step drawn before the pulse resets back to -1/100% -- see
// heart_pulse_step_at). A grow-then-settle swell -- the settle
// frame itself needs no table entry since -1 already means "at rest."
static const int16_t HEART_PULSE_SCALE_PERCENT[HEART_PULSE_STEP_COUNT] = {
  108, 124, 114, 104,
};

static int16_t heart_pulse_scale_percent(void) {
  if (s_heart_pulse_step < 0 || s_heart_pulse_step >= HEART_PULSE_STEP_COUNT) {
    return 100;
  }
  return HEART_PULSE_SCALE_PERCENT[s_heart_pulse_step];
}


static void draw_icon_in_rect(GContext *ctx, Icon icon, GRect frame) {
  if (icon.bitmap) {
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    graphics_draw_bitmap_in_rect(ctx, icon.bitmap, frame);
  } else if (icon.pdc) {
    // Drawn at the icon's native bounding box (WEATHER_ICON_SIZE, matching
    // the source SVGs' 25x25 viewBox) rather than scaled via
    // gdraw_command_image_set_bounds_size -- frame is always sized to
    // WEATHER_ICON_SIZE by callers, so offset alone is enough. The heart
    // icon is the one exception (see heart_pulse_scale_percent), which is
    // why its bounds_size is (re)set unconditionally below rather than
    // left at whatever the image last happened to have.
    //
    // On (the default) -- gives the precise-path stroke/fill commands
    // svg2pdc.py emits smooth edges instead of hard aliased ones.
    graphics_context_set_antialiased(ctx, true);
    GPoint offset = frame.origin;
    if (icon.pdc == s_heart_icon_image) {
      int16_t percent = heart_pulse_scale_percent();
      int16_t size = frame.size.w * percent / 100;
      gdraw_command_image_set_bounds_size(icon.pdc, GSize(size, size));
      // Grow around the icon's own center rather than its top-left corner,
      // so it reads as a pulse instead of the icon shifting down-right.
      offset.x -= (size - frame.size.w) / 2;
      offset.y -= (size - frame.size.h) / 2;

      // heart-icon.pdc's interior EKG "pulse" stroke (command index 1 --
      // reordered after the outline command so it draws on top of the
      // outline's fill instead of being painted over by it, see
      // THIRD_PARTY_NOTICES.md) is meant to read as an active heartbeat
      // monitor flourish only while the pulse animation is actually
      // running, not as a permanent part of the icon at rest. Toggling its
      // stroke color unconditionally on every draw (rather than, say, once
      // when the pulse starts/stops) is what makes this correct even
      // across a theme color change -- retint_icons() resets every
      // command's stroke to the new text color, including this one, so
      // leaving it toggled off any other way would let a color change
      // silently reveal it while idle.
      bool pulsing = s_heart_pulse_step >= 0 && s_heart_pulse_step < HEART_PULSE_STEP_COUNT;
      GDrawCommand *pulse_stroke = gdraw_command_list_get_command(
          gdraw_command_image_get_command_list(icon.pdc), 1);
      if (pulse_stroke) {
        gdraw_command_set_stroke_color(pulse_stroke, pulsing ? s_color_text : GColorClear);
      }
    } else {
      // Weather icons: see weather_anim.c. The step only ever belongs to
      // the icon currently on screen (start_weather_animation cancels any
      // previous one), same as when these branches lived here.
      for (int i = 0; i < WEATHER_ICON_COUNT; i++) {
        if (icon.pdc == s_weather_icon_images[i]) {
          weather_anim_apply_pose(icon.pdc, i, s_weather_anim_step,
                                  s_color_text, s_color_background);
          break;
        }
      }
    }
    gdraw_command_image_draw(ctx, icon.pdc, offset);
  }
}

// The remaining icon bitmaps (battery) are declared with
// memoryFormat "8Bit" in package.json and are hard-alpha-thresholded PNGs
// (fully opaque or fully transparent, no soft edges -- see CLAUDE.md), so
// every opaque pixel's GColor8 byte has its top 2 (alpha) bits set
// regardless of its RGB. That means recoloring is safe to do by stomping
// any opaque byte with the target color's own .argb (alpha bits included)
// and leaving transparent (0x00) bytes untouched -- no palette remap
// needed, since 8Bit format has no palette table to remap in the first
// place. GCompOpSet then draws each bitmap using this stored color as-is.
static void retint_bitmap_to_color(GBitmap *bitmap, GColor color) {
  GRect bounds = gbitmap_get_bounds(bitmap);
  uint8_t *data = gbitmap_get_data(bitmap);
  uint16_t stride = gbitmap_get_bytes_per_row(bitmap);
  for (int16_t y = 0; y < bounds.size.h; y++) {
    uint8_t *row = data + y * stride;
    for (int16_t x = 0; x < bounds.size.w; x++) {
      if (row[x] & 0xC0) {
        row[x] = color.argb;
      }
    }
  }
}

// Fill and stroke retint to two DIFFERENT colors, not one. svg2pdc.py's
// source SVGs draw closed shapes with fill="#FFFFFF" (whatever's behind
// them) and stroke="#000000" (ink) -- e.g. weather-generic.pdc's sun and
// cloud are overlapping closed shapes where the cloud's white fill is
// what hides the sun's covered portion. Retinting both to the same ink
// color (the old behavior) turned every closed shape into a solid
// same-colored blob: harmless for icons whose closed shapes don't
// overlap, but for weather-generic it also destroyed the fill's real
// job, so nothing occluded the sun and its hidden portion showed through
// once retinted. Using the actual theme background color for fill
// (instead of ink, or instead of leaving it fully transparent) restores
// that occlusion exactly, because gdraw_command_list_iterate draws
// commands in the same order svg2pdc.py serialized them in -- the same
// document order the source SVG itself relies on for correct z-order.
// An open path's fill is left alone on purpose -- see FILL_COLOR_PLACEHOLDER
// vs FILL_COLOR_CLEAR in that script. Pebble fills an open path by
// implicitly closing it back to its start point, and stomping that clear
// fill back to an opaque color here would put a filled wedge across every
// multi-point open command that isn't in the source art (confirmed
// against freakified/TimeStylePebble's own HEALTH_STEPS.pdc, which uses
// the same clear-fill-for-open-paths convention).
typedef struct {
  GColor fill;
  GColor stroke;
} RetintColors;

static bool retint_pdc_command(GDrawCommand *command, uint32_t index, void *context) {
  RetintColors *colors = (RetintColors *)context;
  if (gdraw_command_get_fill_color(command).a != 0) {
    gdraw_command_set_fill_color(command, colors->fill);
  }
  gdraw_command_set_stroke_color(command, colors->stroke);
  return true;
}

static void retint_pdc_to_colors(GDrawCommandImage *image, GColor fill, GColor stroke) {
  if (!image) return;
  RetintColors colors = { .fill = fill, .stroke = stroke };
  gdraw_command_list_iterate(gdraw_command_image_get_command_list(image), retint_pdc_command, &colors);
}

static void retint_icons(GColor background, GColor text) {
  for (int i = 0; i < WEATHER_ICON_COUNT; i++) {
    retint_pdc_to_colors(s_weather_icon_images[i], background, text);
  }
  retint_pdc_to_colors(s_steps_icon_image, background, text);
  retint_pdc_to_colors(s_heart_icon_image, background, text);
  retint_pdc_to_colors(s_feels_like_icon_image, background, text);
  retint_pdc_to_colors(s_sunrise_icon_image, background, text);
  retint_pdc_to_colors(s_sunset_icon_image, background, text);
  retint_pdc_to_colors(s_high_low_icon_image, background, text);
  for (int i = 0; i < BATTERY_ICON_LEVEL_COUNT; i++) {
    retint_bitmap_to_color(s_battery_icon_bitmaps[i], text);
  }
  retint_bitmap_to_color(s_battery_icon_charging_bitmap, text);
}

// Ascending thresholds matching the battery-icon-*.png assets -- order must
// match the resource id array in main_window_load. 10% doubles as "low
// battery" (see resources/images/THIRD_PARTY_NOTICES.md).
static const uint8_t BATTERY_ICON_LEVELS[BATTERY_ICON_LEVEL_COUNT] = {
  10, 25, 50, 75, 100,
};

// Picks the smallest available icon level >= the real percent (e.g. 47%
// shows the 50% icon) so the icon never overstates charge remaining -- the
// exact number is already shown alongside it (see get_slot_content).
static int battery_icon_level_index(uint8_t percent) {
  for (int i = 0; i < BATTERY_ICON_LEVEL_COUNT; i++) {
    if (percent <= BATTERY_ICON_LEVELS[i]) {
      return i;
    }
  }
  return BATTERY_ICON_LEVEL_COUNT - 1;
}

// The bottom edge of the minute row -- the anchor a ROW_POSITION_BOTTOM wide
// row centers itself below. Shared by draw_wide_row and draw_wide_date_row
// so both position the same way regardless of which one ends up in the
// bottom slot.
static int16_t minutes_bottom_for(GRect bounds) {
  return time_row1_top_for(bounds) + TIME_ROW_HEIGHT + TIME_ROW_GAP + TIME_ROW_HEIGHT;
}

// SLOT_DATE has no icon, so it doesn't go through the generic icon+text
// draw_wide_row path -- it's plain centered text, same look as the
// pre-migration always-on-top date row. Usable in either the top or bottom
// wide slot.
static void draw_wide_date_row(GContext *ctx, GRect bounds, RowPosition position) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char buf[16];
  snprintf(buf, sizeof(buf), "%s %02d", MONTH_ABBR[t->tm_mon], t->tm_mday);

  int16_t row_top;
  if (position == ROW_POSITION_TOP) {
    // Centered in the space between the top edge and the top of the hour
    // row, not a fixed offset -- see time_row1_top_for.
    row_top = (time_row1_top_for(bounds) - DATE_ROW_HEIGHT) / 2;
  } else {
    int16_t minutes_bottom = minutes_bottom_for(bounds);
    int16_t available_below = bounds.size.h - minutes_bottom;
    row_top = minutes_bottom + (available_below - DATE_ROW_HEIGHT) / 2;
  }
  graphics_context_set_text_color(ctx, s_color_text);
  GRect frame = GRect(0, row_top, bounds.size.w, DATE_ROW_HEIGHT);
  graphics_draw_text(ctx, buf, s_badge_font, frame, GTextOverflowModeFill,
                      GTextAlignmentCenter, NULL);
}

// One glitchy redraw of a whole time row -- see TIME_ANIM_STEP_COUNT above
// for why this can't operate per-row/per-glyph the way the browser mockup
// did. Picks one of three looks each call (position jitter, a two-color
// offset double-draw standing in for a chromatic-aberration split, or a
// full dropout), then independently, on top of whichever of those just
// drew, sometimes tears a horizontal strip back out with a flat bar in the
// background color -- a cheap scanline-drop look. primary/split are the
// row's own color and the *other* row's color respectively (hour: accent
// primary, text split; minute: text primary, accent split), so a split
// frame always shows both colors from the actual palette rather than an
// unrelated third one.
static void draw_glitch_row(GContext *ctx, const char *text, GRect rest_rect,
                             GColor primary, GColor split) {
  int mode = rand() % 3;
  if (mode == 0) {
    GRect frame = rest_rect;
    frame.origin.x += (rand() % (2 * GLITCH_JITTER_MAX_X + 1)) - GLITCH_JITTER_MAX_X;
    frame.origin.y += (rand() % (2 * GLITCH_JITTER_MAX_Y + 1)) - GLITCH_JITTER_MAX_Y;
    graphics_context_set_text_color(ctx, primary);
    graphics_draw_text(ctx, text, s_time_font, frame,
                        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (mode == 1) {
    // Dropout -- this frame renders nothing for the row at all.
  } else {
    GRect left = rest_rect, right = rest_rect;
    left.origin.x -= GLITCH_SPLIT_OFFSET;
    right.origin.x += GLITCH_SPLIT_OFFSET;
    graphics_context_set_text_color(ctx, split);
    graphics_draw_text(ctx, text, s_time_font, left,
                        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    graphics_context_set_text_color(ctx, primary);
    graphics_draw_text(ctx, text, s_time_font, right,
                        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }

  if (rand() % 100 < GLITCH_TEAR_CHANCE_PERCENT) {
    int16_t bar_h = GLITCH_TEAR_HEIGHT_MIN +
        (rand() % (GLITCH_TEAR_HEIGHT_MAX - GLITCH_TEAR_HEIGHT_MIN + 1));
    int16_t bar_y = rest_rect.origin.y + (rand() % rest_rect.size.h);
    graphics_context_set_fill_color(ctx, s_color_background);
    graphics_fill_rect(ctx, GRect(rest_rect.origin.x - 6, bar_y,
                                   rest_rect.size.w + 12, bar_h), 0, GCornerNone);
  }
}

static void draw_time(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char hours[4];
  static char minutes[4];
  strftime(hours, sizeof(hours), s_use_24h_time ? "%H" : "%I", t);
  strftime(minutes, sizeof(minutes), "%M", t);

  int16_t time_row1_top = time_row1_top_for(bounds);
  int16_t time_row2_top = time_row1_top + TIME_ROW_HEIGHT + TIME_ROW_GAP;
  GRect hour_rect = GRect(0, time_row1_top, bounds.size.w, TIME_ROW_HEIGHT);
  GRect minute_rect = GRect(0, time_row2_top, bounds.size.w, TIME_ROW_HEIGHT);

  bool hour_glitchy = s_hours_glitch_step >= 0 && s_hours_glitch_step < TIME_ANIM_STEP_COUNT;
  bool minute_glitchy = s_minutes_glitch_step >= 0 && s_minutes_glitch_step < TIME_ANIM_STEP_COUNT;

  // Accent color highlights the hour row only; minutes use the base text
  // color, same as everything else on the face.
  if (hour_glitchy) {
    draw_glitch_row(ctx, hours, hour_rect, s_color_accent, s_color_text);
  } else {
    graphics_context_set_text_color(ctx, s_color_accent);
    graphics_draw_text(ctx, hours, s_time_font, hour_rect,
                        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
  if (minute_glitchy) {
    draw_glitch_row(ctx, minutes, minute_rect, s_color_text, s_color_accent);
  } else {
    graphics_context_set_text_color(ctx, s_color_text);
    graphics_draw_text(ctx, minutes, s_time_font, minute_rect,
                        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}

// Horizontal center shared by every narrow (left/right) badge, regardless of
// what it's showing: the midpoint between the time block's measured edge and
// the safe circle's edge on the given side -- so the gap from the time block
// to the badge equals the gap from the badge to the safe edge, by
// construction, on both sides. Always the same fixed point regardless of
// content: an earlier version clamped this inward for wide live content
// (e.g. a 3-digit bpm reading, or steps' "999K"), which both broke the
// equal-gap symmetry and made the badge's position depend on its own
// live value -- confirmed on-device shifting a 2-digit bpm reading (which
// happened to land inside the clamp's safe range and looked "properly
// centered") away from a 3-digit one (which didn't). Every slot type's
// realistic text at this badge font size fits well within the natural gap
// on either side of this point; only a pathological, already-considered-
// tight value (steps' documented 999K cap) could theoretically brush the
// screen edge here, which is an acceptable tradeoff for a position that's
// otherwise always correct and always stable.
//
// Cached by compute_narrow_badge_column_centers (called once from
// main_window_load) rather than recomputed here -- bounds and s_time_font
// are both fixed for the lifetime of the window, so this position never
// changes, but draw_narrow_badge/draw_narrow_date_badge run on every canvas
// redraw. graphics_text_layout_get_content_size isn't free, and canvas
// redraws happen far more often than "occasionally" -- every glitch/pulse/
// weather-transition animation frame redraws the whole canvas (see the
// "Redraw regions" investigation for issue #75), so this was being
// recomputed dozens of times a second during any animation burst for a
// value that can only ever change if the font or screen size did.
static int16_t s_narrow_badge_column_center_x[2];  // [0] = left, [1] = right

static int16_t narrow_badge_column_center_x(bool on_right) {
  return s_narrow_badge_column_center_x[on_right ? 1 : 0];
}

static void compute_narrow_badge_column_centers(GRect bounds) {
  SafeArea area = safe_area_for(bounds);
  GSize widest_digits = graphics_text_layout_get_content_size(
      "88", s_time_font, GRect(0, 0, bounds.size.w, TIME_ROW_HEIGHT),
      GTextOverflowModeFill, GTextAlignmentCenter);
  // Compute the offset from center as a single magnitude, then apply it
  // symmetrically (center +/- offset) -- computing "center + A" and
  // "center + B" separately per side and dividing each independently can
  // truncate the two sides differently even though the underlying math is
  // symmetric: integer division truncates toward zero, which moves a
  // below-center value away from center but an above-center value toward
  // it, silently breaking the mirror. A single shared offset can't do that.
  int16_t column_offset = (widest_digits.w / 2 + area.safe_radius) / 2;
  s_narrow_badge_column_center_x[0] = area.center_x - column_offset;
  s_narrow_badge_column_center_x[1] = area.center_x + column_offset;
}

// Caches the result of graphics_text_layout_get_content_size against the
// text it was measured from, so a redraw that re-passes the same string
// (the common case -- most slots aren't the one animating on any given
// frame) can skip the remeasure entirely. Same motivation as
// compute_narrow_badge_column_centers above: draw_narrow_badge/
// draw_narrow_date_badge/draw_wide_row all run on every canvas redraw, and
// graphics_text_layout_get_content_size isn't free. Box/font/alignment
// arguments aren't part of the cache key -- each call site always passes
// the same ones (bounds.size.w is fixed for the window's lifetime, same
// reasoning as the column-center cache), so text content is the only thing
// that actually varies.
typedef struct {
  char text[SLOT_TEXT_LEN];
  GSize size;
  bool valid;
} MeasuredTextCache;

static GSize measure_text_cached(MeasuredTextCache *cache, const char *text,
                                  GFont font, GRect box,
                                  GTextOverflowMode overflow,
                                  GTextAlignment alignment) {
  if (cache->valid && strncmp(cache->text, text, sizeof(cache->text)) == 0) {
    return cache->size;
  }
  cache->size = graphics_text_layout_get_content_size(text, font, box, overflow, alignment);
  strncpy(cache->text, text, sizeof(cache->text) - 1);
  cache->text[sizeof(cache->text) - 1] = '\0';
  cache->valid = true;
  return cache->size;
}

// Narrow badge: icon above a text value, centered at the screen's true
// vertical center — where the inscribed circle is at its widest. Shared by
// every slot type except SLOT_DATE (see draw_narrow_date_badge). Indexed
// [0]=left, [1]=right, same convention as s_narrow_badge_column_center_x --
// left and right can hold different slot types with different text, so
// each needs its own cache entry. text2, if non-NULL, is a second line
// stacked under text (High/low) -- graphics_draw_text's Fill mode flattens
// a "\n" into a space, so each line is drawn on its own.
static MeasuredTextCache s_narrow_badge_text_cache[2];
static MeasuredTextCache s_narrow_badge_text2_cache[2];

static void draw_narrow_badge(GContext *ctx, GRect bounds, SafeArea area,
                               bool on_right, Icon icon, int16_t icon_size,
                               const char *text, const char *text2) {
  int16_t column_center_x = narrow_badge_column_center_x(on_right);

  GSize text_size = measure_text_cached(
      &s_narrow_badge_text_cache[on_right ? 1 : 0], text, s_badge_font,
      GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);
  GSize text2_size = GSizeZero;
  if (text2) {
    text2_size = measure_text_cached(
        &s_narrow_badge_text2_cache[on_right ? 1 : 0], text2, s_badge_font,
        GRect(0, 0, bounds.size.w, 30),
        GTextOverflowModeFill, GTextAlignmentCenter);
  }

  int16_t content_height = icon_size + NARROW_BADGE_ICON_GAP + text_size.h +
                           (text2 ? 2 + text2_size.h : 0);
  int16_t content_top = area.center_y - content_height / 2;

  draw_icon_in_rect(
      ctx, icon,
      GRect(column_center_x - icon_size / 2, content_top, icon_size, icon_size));

  // graphics_text_layout_get_content_size() understates the width
  // actually needed to render longer strings (5+ characters) with this
  // font -- confirmed by A/B testing plain ASCII "AB15C": in a box sized
  // to text_size.w + 2, graphics_draw_text silently drops the leading
  // character ("A"); padded generously wider, all 5 render correctly.
  // Use generous fixed padding rather than the exact measured width.
  // (A second, separate bug affects any string containing the degree
  // glyph specifically -- no amount of padding fixed that one; see
  // format_weather_text and CLAUDE.md.)
  graphics_context_set_text_color(ctx, s_color_text);
  graphics_draw_text(
      ctx, text, s_badge_font,
      GRect(column_center_x - text_size.w / 2 - 20, content_top + icon_size + NARROW_BADGE_ICON_GAP, text_size.w + 40, text_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  if (text2) {
    graphics_draw_text(
        ctx, text2, s_badge_font,
        GRect(column_center_x - text2_size.w / 2 - 20,
              content_top + icon_size + NARROW_BADGE_ICON_GAP + text_size.h + 2,
              text2_size.w + 40, text2_size.h + 6),
        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}

// SLOT_DATE's narrow-badge rendering: no icon, so instead of icon-above-text
// it's two centered text lines -- month abbreviation above day number (per
// draw_wide_date_row's single-line "JUL 30", split across two rows here
// since a narrow badge doesn't have the horizontal room for one line).
// Indexed [0]=left, [1]=right, same reasoning as s_narrow_badge_text_cache
// -- SLOT_DATE can be assigned to either narrow position independently.
static MeasuredTextCache s_narrow_date_month_cache[2];
static MeasuredTextCache s_narrow_date_day_cache[2];

static void draw_narrow_date_badge(GContext *ctx, GRect bounds, SafeArea area,
                                    bool on_right) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char month_buf[8];
  static char day_buf[8];
  snprintf(month_buf, sizeof(month_buf), "%s", MONTH_ABBR[t->tm_mon]);
  snprintf(day_buf, sizeof(day_buf), "%02d", t->tm_mday);

  int16_t column_center_x = narrow_badge_column_center_x(on_right);
  int cache_index = on_right ? 1 : 0;

  GSize month_size = measure_text_cached(
      &s_narrow_date_month_cache[cache_index], month_buf, s_badge_font,
      GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);
  GSize day_size = measure_text_cached(
      &s_narrow_date_day_cache[cache_index], day_buf, s_badge_font,
      GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);

  int16_t content_height = month_size.h + 2 + day_size.h;
  int16_t content_top = area.center_y - content_height / 2;

  graphics_context_set_text_color(ctx, s_color_text);
  graphics_draw_text(
      ctx, month_buf, s_badge_font,
      GRect(column_center_x - month_size.w / 2 - 20, content_top, month_size.w + 40, month_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_draw_text(
      ctx, day_buf, s_badge_font,
      GRect(column_center_x - day_size.w / 2 - 20, content_top + month_size.h + 2, day_size.w + 40, day_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void format_weather_text(int32_t temp, char *buf, size_t len) {
  // No degree sign -- graphics_draw_text silently drops the *leading*
  // character of any string containing it in a narrow badge box (isolated
  // via extensive A/B testing: box width/position/alignment/glyph-bounds
  // fixes all failed to help specifically this glyph, while identical
  // ASCII-only strings of the same length rendered fine -- see CLAUDE.md).
  // No "F"/"C" unit letter either, same treatment as battery's dropped "%":
  // a bare number for both units keeps this consistent (Fahrenheit used to
  // be singled out with a trailing "F" while Celsius got nothing) and keeps
  // the narrow badge's width away from the digit-collision margin an extra
  // character would cost (see steps' "999K" clamp for the same concern).
  if (temp == NO_TEMP_READING) {
    snprintf(buf, len, "..");
  } else {
    snprintf(buf, len, "%d", (int)temp);
  }
}

// Whichever of the next sunrise/sunset comes first, formatted like the main
// time (12/24-hour, leading zero), with the matching icon. "--" once both
// have passed, which only happens if weather hasn't refreshed in hours.
// Narrow badges drop the colon: "17:08" (5 characters) runs into the minute
// digits on emery, while "1708" is the same width as Steps' "999K", which
// is known to fit (see get_slot_content).
static void get_sun_content(bool narrow, Icon *icon_out, char *text_out, size_t text_len) {
  time_t now = time(NULL);
  bool has_sunrise = s_next_sunrise > now;
  bool has_sunset = s_next_sunset > now;
  bool show_sunrise = has_sunrise && (!has_sunset || s_next_sunrise < s_next_sunset);
  icon_out->pdc = (show_sunrise || !has_sunset) ? s_sunrise_icon_image : s_sunset_icon_image;
  if (!has_sunrise && !has_sunset) {
    snprintf(text_out, text_len, "--");
    return;
  }
  time_t next = show_sunrise ? s_next_sunrise : s_next_sunset;
  const char *format = narrow ? (s_use_24h_time ? "%H%M" : "%I%M")
                              : (s_use_24h_time ? "%H:%M" : "%I:%M");
  strftime(text_out, text_len, format, localtime(&next));
}

// Resolves a SlotType to its current icon/size/value text, for a narrow
// (left/right) or wide (top/bottom) slot. Only handles the
// slot types that render as icon+text (Heart/Steps/Battery/Weather/Feels
// like/Sunrise/High-low) -- SLOT_NONE and SLOT_DATE are handled by their callers before
// reaching here (see draw_narrow_slot/draw_wide_slot), so they fall through
// to the same NULL-icon default as any unhandled value.
static void get_slot_content(SlotType type, bool narrow, Icon *icon_out, int16_t *icon_size_out,
                              char *text_out, size_t text_len) {
  *icon_out = (Icon){0};
  switch (type) {
    case SLOT_HEART:
      icon_out->pdc = s_heart_icon_image;
      *icon_size_out = HEART_ICON_SIZE;
      if (s_heart_rate_bpm == NO_HEART_RATE_READING) {
        snprintf(text_out, text_len, "--");
      } else {
        snprintf(text_out, text_len, "%d", (int)s_heart_rate_bpm);
      }
      break;
    case SLOT_STEPS:
      icon_out->pdc = s_steps_icon_image;
      *icon_size_out = STEPS_ICON_SIZE;
      if (s_steps_count == NO_STEPS_READING) {
        snprintf(text_out, text_len, "--");
      } else if (s_steps_count >= 1000) {
        // Rounded to the nearest whole K, not floored/truncated -- e.g.
        // 10,400 -> "10K", 10,600 -> "11K". Clamped to 999K so the string
        // never exceeds 4 characters ("999K") -- a real >=999,500 daily
        // step count isn't physically reachable, but an unclamped 5-char
        // "1000K"+ was confirmed (on emery) to collide with the time
        // digits in a narrow badge, the same overlap failure mode as the
        // pre-existing battery/weather narrow-badge gotchas (see CLAUDE.md).
        int32_t thousands = (s_steps_count + 500) / 1000;
        if (thousands > 999) thousands = 999;
        snprintf(text_out, text_len, "%dK", (int)thousands);
      } else {
        snprintf(text_out, text_len, "%d", (int)s_steps_count);
      }
      break;
    case SLOT_BATTERY:
      if (s_battery_charging) {
        icon_out->bitmap = s_battery_icon_charging_bitmap;
      } else {
        int level_index = battery_icon_level_index(s_battery_percent);
        icon_out->bitmap = s_battery_icon_bitmaps[level_index];
      }
      *icon_size_out = BATTERY_ICON_SIZE;
      // Bare number, no "%" -- the stock font's "%" glyph has two tiny
      // isolated dot marks that alias into a checkerboard at any point
      // size we use (not just 24px, as first assumed); the battery icon
      // already makes the value's meaning clear without the symbol.
      snprintf(text_out, text_len, "%d", s_battery_percent);
      break;
    case SLOT_WEATHER:
      format_weather_text(s_weather_temp, text_out, text_len);
      icon_out->pdc = s_weather_icon_images[s_weather_icon_index];
      *icon_size_out = WEATHER_ICON_SIZE;
      break;
    case SLOT_FEELS_LIKE:
      format_weather_text(s_weather_feels_like, text_out, text_len);
      icon_out->pdc = s_feels_like_icon_image;
      *icon_size_out = FEELS_LIKE_ICON_SIZE;
      break;
    case SLOT_SUNRISE_SUNSET:
      get_sun_content(narrow, icon_out, text_out, text_len);
      *icon_size_out = SUN_ICON_SIZE;
      break;
    case SLOT_HIGH_LOW:
      icon_out->pdc = s_high_low_icon_image;
      *icon_size_out = HIGH_LOW_ICON_SIZE;
      if (s_weather_high == NO_TEMP_READING || s_weather_low == NO_TEMP_READING) {
        snprintf(text_out, text_len, "..");
      } else {
        // Narrow badges stack high over low: "-2/-11" (6 characters) is
        // far wider than the 4 that fit beside the time digits on emery.
        snprintf(text_out, text_len, narrow ? "%d\n%d" : "%d/%d",
                 (int)s_weather_high, (int)s_weather_low);
      }
      break;
    case SLOT_NONE:
    case SLOT_DATE:
    default:
      *icon_size_out = 0;
      text_out[0] = '\0';
      break;
  }
}

// Left/right slot: whichever complication the user assigned, drawn as a
// narrow icon-above-text badge -- or, for SLOT_DATE, two stacked text lines
// (see draw_narrow_date_badge). Both badges share the same fixed column
// position regardless of type or value (see narrow_badge_column_center_x).
static void draw_narrow_slot(GContext *ctx, GRect bounds, SafeArea area,
                              SlotType type, bool on_right) {
  if (type == SLOT_NONE) return;
  if (type == SLOT_DATE) {
    draw_narrow_date_badge(ctx, bounds, area, on_right);
    return;
  }

  Icon icon;
  int16_t icon_size;
  static char text[SLOT_TEXT_LEN];
  get_slot_content(type, /*narrow=*/true, &icon, &icon_size, text, sizeof(text));
  // A "\n" splits the value into two stacked lines (see draw_narrow_badge).
  char *text2 = strchr(text, '\n');
  if (text2) *text2++ = '\0';
  draw_narrow_badge(ctx, bounds, area, on_right, icon, icon_size, text, text2);
}

// Wide (icon left, value right, centered as one unit) row shared by the top
// and bottom slots. Uses s_badge_font, PixelRound.ttf at pixelHeight 14 —
// this font's 7-row grid fills its entire 490-unit em (unitsPerEm == 7 *
// cell size), so pixelHeight equals actual rendered height exactly, unlike
// the old VisitorTT1-based font. 14 == 2*7, landing each grid cell on an
// exact 2-physical-pixel square, and is also one of this font's clean sizes
// with no FreeType mono-hinting advance-width bug (see CLAUDE.md) — no
// trackingAdjust needed.
// Indexed by RowPosition -- top and bottom can hold different slot types
// with different text, same reasoning as s_narrow_badge_text_cache.
static MeasuredTextCache s_wide_row_text_cache[2];

static void draw_wide_row(GContext *ctx, GRect bounds, SafeArea area, RowPosition position,
                           Icon icon, int16_t icon_size, const char *text) {
  GSize text_size = measure_text_cached(
      &s_wide_row_text_cache[position], text, s_badge_font,
      GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentLeft);

  int16_t total_width = icon_size + WIDE_ROW_ICON_GAP + text_size.w;

  // Centered in the available space above the hour row (top) or below the
  // minute row (bottom) -- not a fixed margin, mirrors draw_wide_date_row's
  // treatment of the same two gaps.
  int16_t row_top;
  if (position == ROW_POSITION_BOTTOM) {
    int16_t minutes_bottom = minutes_bottom_for(bounds);
    int16_t available_below = bounds.size.h - minutes_bottom;
    row_top = minutes_bottom + (available_below - icon_size) / 2;
  } else {
    int16_t available_above = time_row1_top_for(bounds);
    row_top = (available_above - icon_size) / 2;
  }
  int16_t start_x = area.center_x - total_width / 2;

  draw_icon_in_rect(ctx, icon, GRect(start_x, row_top, icon_size, icon_size));

  // PixelRound.ttf renders text top-anchored (ink starts exactly at the
  // GRect's top edge, no descent margin -- see the layout comment above
  // time_row1_top_for), so centering the text vertically against the icon
  // means explicitly offsetting its top by half the leftover height, not
  // relying on any implicit centering the old font's ascent/descent used
  // to give.
  int16_t text_top = row_top + (icon_size - text_size.h) / 2;
  graphics_context_set_text_color(ctx, s_color_text);
  // Generously padded width, not the tight measured value -- see the
  // graphics_text_layout_get_content_size gotcha in draw_narrow_badge;
  // the same understated-width behavior can drop this row's leading
  // character too for a long enough value.
  graphics_draw_text(
      ctx, text, s_badge_font,
      GRect(start_x + icon_size + WIDE_ROW_ICON_GAP, text_top, text_size.w + 40, text_size.h),
      GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

// Top/bottom slot: whichever complication the user assigned, drawn as a
// wide icon+value row -- or, for SLOT_DATE, the plain centered date text
// (see draw_wide_date_row).
static void draw_wide_slot(GContext *ctx, GRect bounds, SafeArea area,
                            RowPosition position, SlotType type) {
  if (type == SLOT_NONE) return;
  if (type == SLOT_DATE) {
    draw_wide_date_row(ctx, bounds, position);
    return;
  }

  Icon icon;
  int16_t icon_size;
  static char text[SLOT_TEXT_LEN];
  get_slot_content(type, /*narrow=*/false, &icon, &icon_size, text, sizeof(text));
  draw_wide_row(ctx, bounds, area, position, icon, icon_size, text);
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  SafeArea area = safe_area_for(bounds);

  graphics_context_set_fill_color(ctx, s_color_background);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  draw_wide_slot(ctx, bounds, area, ROW_POSITION_TOP, s_top_slot);
  draw_time(ctx, bounds);
  draw_wide_slot(ctx, bounds, area, ROW_POSITION_BOTTOM, s_bottom_slot);

  draw_narrow_slot(ctx, bounds, area, s_left_slot, /*on_right=*/false);
  draw_narrow_slot(ctx, bounds, area, s_right_slot, /*on_right=*/true);
}

// ============================================================================
// AppMessage / settings
// ============================================================================

static void request_weather_update() {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_requestWeatherUpdate, s_use_fahrenheit ? 1 : 0);
  app_message_outbox_send();
}

// Cancels the weather-icon animation timer, if one is currently running,
// and resets the shared step back to -1 (at rest). Shared by
// main_window_unload, the animationsEnabled-off path in
// inbox_received_callback, and start_weather_animation() below, which
// calls this before starting its own timer, so that changing weather icons
// mid-animation can't leave a previous icon's animation running (and
// forcing pointless redraws) after a new icon has already taken its place;
// only one weather-icon transition should ever be animating at a time,
// matching inbox_received_callback's own icon-changed dispatch, which only
// ever starts one animation per incoming update.
// Whether health tracking currently reports the wearer asleep. Checked only
// when an animation is about to start, so it costs one peek per trigger.
static bool wearer_is_asleep(void) {
#if defined(PBL_HEALTH)
  return (health_service_peek_current_activities() &
          (HealthActivitySleep | HealthActivityRestfulSleep)) != 0;
#else
  return false;
#endif
}

// The single gate every start_*_animation checks: the user's animations
// toggle, plus the optional pause while asleep (issue #146).
static bool animations_active(void) {
  if (!s_animations_enabled) return false;
  return !(s_pause_animations_asleep && wearer_is_asleep());
}

static void cancel_all_weather_anim_timers(void) {
  if (s_weather_anim_timer) {
    app_timer_cancel(s_weather_anim_timer);
    s_weather_anim_timer = NULL;
  }
  s_weather_anim_step = -1;
}

static int64_t now_ms(void) {
  time_t seconds;
  uint16_t millis;
  time_ms(&seconds, &millis);
  return (int64_t)seconds * 1000 + millis;
}

// The pulse step to show elapsed_ms into a pulse, or -1 once it's over.
// Rounds to the nearest HEART_PULSE_INTERVAL_MS boundary, so sampling it
// every ANIM_FRAME_INTERVAL_MS keeps each step within about half a frame
// of where its own 70 ms timer used to put it. Alongside a glitch, the
// pulse settles one frame after the glitch does.
static int heart_pulse_step_at(int64_t elapsed_ms) {
  if (elapsed_ms < 0) elapsed_ms = 0;  // wall clock moved backwards
  int64_t step = (elapsed_ms + HEART_PULSE_INTERVAL_MS / 2) / HEART_PULSE_INTERVAL_MS;
  return step >= HEART_PULSE_STEP_COUNT ? -1 : (int)step;
}

// Advances the glitch by one step per firing (unchanged from when it had
// its own timer) and resamples the pulse by elapsed time, then reschedules
// only while either is still mid-animation -- a brief burst, not a
// free-running timer between ticks (see CLAUDE.md). A glitch row's step is
// reset to -1 the moment its settle frame (step == TIME_ANIM_STEP_COUNT) is
// reached, both to mark it done and so the *next* tick's
// start_time_animation begins from a clean -1.
static void anim_frame_timer_callback(void *context) {
  s_anim_frame_timer = NULL;
  if (s_hours_glitch_step >= 0) s_hours_glitch_step++;
  if (s_minutes_glitch_step >= 0) s_minutes_glitch_step++;
  if (s_hours_glitch_step >= TIME_ANIM_STEP_COUNT) s_hours_glitch_step = -1;
  if (s_minutes_glitch_step >= TIME_ANIM_STEP_COUNT) s_minutes_glitch_step = -1;
  if (s_heart_pulse_step >= 0) {
    s_heart_pulse_step = heart_pulse_step_at(now_ms() - s_heart_pulse_started_ms);
  }
  layer_mark_dirty(s_canvas_layer);
  if (s_hours_glitch_step >= 0 || s_minutes_glitch_step >= 0 || s_heart_pulse_step >= 0) {
    s_anim_frame_timer = app_timer_register(ANIM_FRAME_INTERVAL_MS, anim_frame_timer_callback, NULL);
  }
}

// Joins whatever burst is already running rather than starting a second
// timer, so an animation starting mid-burst shares its frames.
static void ensure_anim_frame_timer(void) {
  if (!s_anim_frame_timer) {
    s_anim_frame_timer = app_timer_register(ANIM_FRAME_INTERVAL_MS, anim_frame_timer_callback, NULL);
  }
}

static void cancel_anim_frame_timer(void) {
  if (s_anim_frame_timer) {
    app_timer_cancel(s_anim_frame_timer);
    s_anim_frame_timer = NULL;
  }
  s_hours_glitch_step = -1;
  s_minutes_glitch_step = -1;
  s_heart_pulse_step = -1;
}

static void weather_anim_timer_callback(void *context) {
  s_weather_anim_timer = NULL;
  if (s_weather_anim_step >= 0) s_weather_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  int16_t step_count = weather_anim_step_count(s_weather_anim_icon_index);
  bool done = s_weather_anim_step < 0 || s_weather_anim_step >= step_count;
  if (s_weather_anim_step >= step_count) s_weather_anim_step = -1;
  if (!done) {
    s_weather_anim_timer = app_timer_register(
        weather_anim_interval_ms(s_weather_anim_icon_index), weather_anim_timer_callback, NULL);
  }
}

// Starts the animation for icon_index (a WEATHER_ICON_INDEX_* constant) --
// see inbox_received_callback, which calls this only when the incoming
// icon index differs from the current one. All 8 weather icons share this
// one state machine; WEATHER_ANIM_STEP_COUNT/WEATHER_ANIM_INTERVAL_MS
// supply each icon's own timing.
static void start_weather_animation(int icon_index) {
  if (!animations_active()) return;
  cancel_all_weather_anim_timers();
  s_weather_anim_icon_index = icon_index;
  s_weather_anim_step = 0;
  s_weather_anim_timer = app_timer_register(
      weather_anim_interval_ms(icon_index), weather_anim_timer_callback, NULL);
}

// Defined in the Health section below.
static bool update_steps_data();
static bool update_heart_rate_data();

static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
  // Clay's `select` fields always send string values (e.g. "1"), never
  // coerced to numbers unlike slider/numeric input — see @rebble/clay's
  // README. Parse via atoi rather than reading ->value->int32.
  Tuple *top_slot_tuple = dict_find(iterator, MESSAGE_KEY_topSlotType);
  if (top_slot_tuple) {
    s_top_slot = (SlotType)atoi(top_slot_tuple->value->cstring);
    persist_write_int(PERSIST_KEY_TOP_SLOT, s_top_slot);
  }

  Tuple *bottom_slot_tuple = dict_find(iterator, MESSAGE_KEY_bottomSlotType);
  if (bottom_slot_tuple) {
    s_bottom_slot = (SlotType)atoi(bottom_slot_tuple->value->cstring);
    persist_write_int(PERSIST_KEY_BOTTOM_SLOT, s_bottom_slot);
  }

  Tuple *left_slot_tuple = dict_find(iterator, MESSAGE_KEY_leftSlotType);
  if (left_slot_tuple) {
    s_left_slot = (SlotType)atoi(left_slot_tuple->value->cstring);
    persist_write_int(PERSIST_KEY_LEFT_SLOT, s_left_slot);
  }

  Tuple *right_slot_tuple = dict_find(iterator, MESSAGE_KEY_rightSlotType);
  if (right_slot_tuple) {
    s_right_slot = (SlotType)atoi(right_slot_tuple->value->cstring);
    persist_write_int(PERSIST_KEY_RIGHT_SLOT, s_right_slot);
  }

  // update_steps_data/update_heart_rate_data skip querying while their slot
  // is hidden, so a slot change that just brought one on screen needs a
  // fresh read here rather than showing a stale (or never-read) value until
  // the next health event. The redraw below covers both.
  update_steps_data();
  update_heart_rate_data();

  Tuple *use_fahrenheit_tuple = dict_find(iterator, MESSAGE_KEY_weatherUseFahrenheit);
  if (use_fahrenheit_tuple) {
    bool new_use_fahrenheit = use_fahrenheit_tuple->value->int32 != 0;
    // Settings saves resend every Clay field, not just the one the user
    // changed, so guard on an actual change here -- otherwise saving any
    // unrelated setting (e.g. accent color) would also trigger a redundant
    // weather refetch. When the unit genuinely changes, the last-fetched
    // reading is in the *old* unit, so request a fresh one immediately
    // instead of leaving a stale/mislabeled number on screen until the
    // next hourly request_weather_update() poll.
    if (new_use_fahrenheit != s_use_fahrenheit) {
      s_use_fahrenheit = new_use_fahrenheit;
      request_weather_update();
    }
    persist_write_bool(PERSIST_KEY_USE_FAHRENHEIT, s_use_fahrenheit);
  }

  Tuple *use_24h_tuple = dict_find(iterator, MESSAGE_KEY_use24HourTime);
  if (use_24h_tuple) {
    s_use_24h_time = use_24h_tuple->value->int32 != 0;
    persist_write_bool(PERSIST_KEY_USE_24H_TIME, s_use_24h_time);
  }

  // Covers every animation currently on the face (the time-row glitch --
  // see s_hours_glitch_step/s_minutes_glitch_step -- and the heart-rate
  // pulse, see s_heart_pulse_step) and is meant to keep covering any future
  // one (battery blink, weather transition -- see issues #57/#58) rather
  // than each animation growing its own toggle. Switching this off mid-
  // animation needs an active reset, not just flipping the bool --
  // start_time_animation/start_heart_pulse_animation only check it on the
  // *next* trigger, so without this an animation already in flight would
  // run to completion (or, worse, get stuck if the app never redraws again
  // before the settings page reopens).
  Tuple *animations_tuple = dict_find(iterator, MESSAGE_KEY_animationsEnabled);
  if (animations_tuple) {
    s_animations_enabled = animations_tuple->value->int32 != 0;
    persist_write_bool(PERSIST_KEY_ANIMATIONS_ENABLED, s_animations_enabled);
    if (!s_animations_enabled) {
      cancel_anim_frame_timer();
      cancel_all_weather_anim_timers();
    }
  }

  // Only affects whether the *next* animation starts (see
  // animations_active), so unlike animationsEnabled there's nothing in
  // flight to reset here.
  Tuple *pause_asleep_tuple = dict_find(iterator, MESSAGE_KEY_pauseAnimationsAsleep);
  if (pause_asleep_tuple) {
    s_pause_animations_asleep = pause_asleep_tuple->value->int32 != 0;
    persist_write_bool(PERSIST_KEY_PAUSE_ANIMATIONS_ASLEEP, s_pause_animations_asleep);
  }

  Tuple *temp_tuple = dict_find(iterator, MESSAGE_KEY_weatherTemp);
  if (temp_tuple) {
    s_weather_temp = temp_tuple->value->int32;
    // pkjs fetches in whatever unit the watch last asked for, which is
    // s_use_fahrenheit (a unit change triggers its own request above).
    s_weather_fetched_at = time(NULL);
    s_weather_is_fahrenheit = s_use_fahrenheit;
    persist_write_int(PERSIST_KEY_WEATHER_TEMP, s_weather_temp);
    persist_write_int(PERSIST_KEY_WEATHER_FETCHED_AT, (int32_t)s_weather_fetched_at);
    persist_write_bool(PERSIST_KEY_WEATHER_FAHRENHEIT, s_weather_is_fahrenheit);
  }

  // Always sent in the same reply as weatherTemp, so it shares
  // s_weather_fetched_at/s_weather_is_fahrenheit rather than tracking its own.
  Tuple *feels_like_tuple = dict_find(iterator, MESSAGE_KEY_weatherFeelsLike);
  if (feels_like_tuple) {
    s_weather_feels_like = feels_like_tuple->value->int32;
    persist_write_int(PERSIST_KEY_WEATHER_FEELS_LIKE, s_weather_feels_like);
  }

  Tuple *sunrise_tuple = dict_find(iterator, MESSAGE_KEY_sunriseNext);
  if (sunrise_tuple) {
    s_next_sunrise = (time_t)sunrise_tuple->value->int32;
    s_sun_times_received = true;
    persist_write_int(PERSIST_KEY_SUNRISE_NEXT, (int32_t)s_next_sunrise);
  }
  Tuple *sunset_tuple = dict_find(iterator, MESSAGE_KEY_sunsetNext);
  if (sunset_tuple) {
    s_next_sunset = (time_t)sunset_tuple->value->int32;
    s_sun_times_received = true;
    persist_write_int(PERSIST_KEY_SUNSET_NEXT, (int32_t)s_next_sunset);
  }
  Tuple *high_tuple = dict_find(iterator, MESSAGE_KEY_weatherHigh);
  if (high_tuple) {
    s_weather_high = high_tuple->value->int32;
    persist_write_int(PERSIST_KEY_WEATHER_HIGH, s_weather_high);
  }
  Tuple *low_tuple = dict_find(iterator, MESSAGE_KEY_weatherLow);
  if (low_tuple) {
    s_weather_low = low_tuple->value->int32;
    persist_write_int(PERSIST_KEY_WEATHER_LOW, s_weather_low);
  }

  Tuple *icon_tuple = dict_find(iterator, MESSAGE_KEY_weatherIconIndex);
  if (icon_tuple) {
    int index = icon_tuple->value->int32;
    if (index >= 0 && index < WEATHER_ICON_COUNT) {
      // Only trigger an icon's own animation on a genuine change, not on
      // every redundant AppMessage sync that happens to resend the same
      // index (e.g. request_weather_update's hourly poll re-confirming
      // unchanged conditions) -- same reasoning as
      // update_heart_rate_data's own new_bpm != s_heart_rate_bpm check.
      bool icon_changed = index != s_weather_icon_index;
      if (icon_changed) {
        start_weather_animation(index);
        persist_write_int(PERSIST_KEY_WEATHER_ICON, index);
      }
      s_weather_icon_index = index;
    }
  }

  // Clay's `color` fields always send an integer (unlike `select`'s string
  // values -- see the leftSlotType/bottomSlotType comment above), so
  // GColorFromHEX can consume the tuple's int32 directly. themeMode itself
  // is intentionally not read here -- it's a config-page-only convenience
  // that fills in these three color pickers with a preset (see
  // custom-clay.js); the watch only ever cares about the resulting colors.
  //
  // Clay resends every field on every settings save, not just the one the
  // user changed (see the weatherUseFahrenheit comment above) -- so these
  // two tuples are present on essentially every save, including ones where
  // the user only touched something unrelated (slot type, animations
  // toggle, ...). Track whether either color actually differs from what's
  // already applied so the retint below (real work: walks every icon's PDC
  // command list plus a per-pixel loop over all 6 battery bitmaps) only
  // runs on a genuine theme change, matching the guarded pattern already
  // used for weatherUseFahrenheit/animationsEnabled in this function.
  bool color_changed = false;

  Tuple *bg_tuple = dict_find(iterator, MESSAGE_KEY_colorBackground);
  if (bg_tuple) {
    GColor new_color_background = GColorFromHEX(bg_tuple->value->int32);
    if (!gcolor_equal(new_color_background, s_color_background)) {
      color_changed = true;
    }
    s_color_background = new_color_background;
    persist_write_int(PERSIST_KEY_COLOR_BACKGROUND, bg_tuple->value->int32);
    window_set_background_color(s_main_window, s_color_background);
  }

  Tuple *text_tuple = dict_find(iterator, MESSAGE_KEY_colorText);
  if (text_tuple) {
    GColor new_color_text = GColorFromHEX(text_tuple->value->int32);
    if (!gcolor_equal(new_color_text, s_color_text)) {
      color_changed = true;
    }
    s_color_text = new_color_text;
    persist_write_int(PERSIST_KEY_COLOR_TEXT, text_tuple->value->int32);
  }

  // Icon fills retint to background too (see retint_icons), so either color
  // changing needs a re-retint -- but Clay's Dark/Light preset picker sends
  // both colorBackground and colorText in the same settings save, and
  // retint_icons() re-walks every icon's command list (plus a per-pixel
  // loop over all 6 battery bitmaps), so retinting once here covers both
  // tuples instead of redoing that work twice for one settings save.
  if (color_changed) {
    retint_icons(s_color_background, s_color_text);
  }

  Tuple *accent_tuple = dict_find(iterator, MESSAGE_KEY_colorAccent);
  if (accent_tuple) {
    s_color_accent = GColorFromHEX(accent_tuple->value->int32);
    persist_write_int(PERSIST_KEY_COLOR_ACCENT, accent_tuple->value->int32);
  }

  layer_mark_dirty(s_canvas_layer);
}

static void inbox_dropped_callback(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage dropped: %d", reason);
}

static void outbox_failed_callback(DictionaryIterator *iterator, AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage outbox failed: %d", reason);
}

// Whether any of the 4 slots currently displays this complication. Every
// layer_mark_dirty() is a full-window repaint (see issue #75), so the
// battery/health handlers below use this to skip redraws -- and, for health,
// skip the queries themselves -- for data nothing on screen shows.
static bool slot_is_shown(SlotType type) {
  return s_top_slot == type || s_bottom_slot == type ||
         s_left_slot == type || s_right_slot == type;
}

// ============================================================================
// Battery
// ============================================================================

static void apply_battery_state(BatteryChargeState charge) {
  s_battery_percent = charge.charge_percent;
  s_battery_charging = charge.is_charging;
}

static void update_battery_data() {
  apply_battery_state(battery_state_service_peek());
}

// Battery state is always tracked (a cheap peek, and it keeps the value
// current if a settings save moves SLOT_BATTERY on screen later), but only
// redraws when the displayed value actually changed and is visible.
static void battery_handler(BatteryChargeState charge) {
  bool changed = charge.charge_percent != s_battery_percent ||
                 charge.is_charging != s_battery_charging;
  apply_battery_state(charge);
  if (changed && slot_is_shown(SLOT_BATTERY)) {
    layer_mark_dirty(s_canvas_layer);
  }
}

// ============================================================================
// Health
// ============================================================================

// Returns whether the displayed step count changed. No-op (and no health
// query) while no slot shows steps -- inbox_received_callback re-calls this
// after any slot change, so the value is fresh the moment it appears.
static bool update_steps_data() {
  if (!slot_is_shown(SLOT_STEPS)) return false;
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricStepCount, start, end);
  int32_t new_steps = (mask & HealthServiceAccessibilityMaskAvailable)
      ? health_service_sum_today(HealthMetricStepCount)
      : NO_STEPS_READING;
  bool changed = new_steps != s_steps_count;
  s_steps_count = new_steps;
  return changed;
}

// Step 0 is drawn on the caller's own repaint; later steps come from the
// shared frame timer (see anim_frame_timer_callback).
static void start_heart_pulse_animation() {
  if (!animations_active()) return;
  s_heart_pulse_step = 0;
  s_heart_pulse_started_ms = now_ms();
  ensure_anim_frame_timer();
}

// Returns whether the displayed bpm changed. Same visibility gate as
// update_steps_data. While hidden, s_heart_rate_initialized is cleared so
// the first reading after the slot reappears is treated like a fresh launch
// (no pulse for "changing" away from a stale value nobody saw).
static bool update_heart_rate_data() {
  if (!slot_is_shown(SLOT_HEART)) {
    s_heart_rate_initialized = false;
    return false;
  }
  time_t now = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricHeartRateBPM, now, now);
  int32_t new_bpm = (mask & HealthServiceAccessibilityMaskAvailable)
      ? health_service_peek_current_value(HealthMetricHeartRateBPM)
      : NO_HEART_RATE_READING;

  // Pulse whenever a refresh actually changes the displayed value, not on
  // every tick_handler/health_handler call regardless of whether anything
  // changed -- health_handler in particular fires on any HealthEventType,
  // including ones unrelated to heart rate, so this comparison is what
  // keeps the icon from pulsing on data that didn't move.
  bool changed = new_bpm != s_heart_rate_bpm;
  if (s_heart_rate_initialized && changed) {
    start_heart_pulse_animation();
  }
  s_heart_rate_bpm = new_bpm;
  s_heart_rate_initialized = true;
  return changed;
}

// Movement and heart-rate events fire often while the wearer is active, and
// each redraw is a full-window repaint (issue #75). tick_handler already
// re-reads both metrics and repaints every minute, so those events are left
// to it (issue #147): the screen lags by at most a minute, and a heart pulse
// starts on the tick's own repaint instead of an extra one. The exceptions:
// HealthEventSignificantUpdate ("all data is considered as outdated", e.g.
// right after subscribing or on a day rollover) refreshes everything right
// away, and a metric still showing its placeholder is filled in as soon as a
// reading exists rather than waiting for the tick. Other event types
// (sleep, HRV, metric alerts) cover nothing this face shows.
static void health_handler(HealthEventType event, void *context) {
  bool changed = false;
  switch (event) {
    case HealthEventSignificantUpdate:
      changed |= update_steps_data();
      changed |= update_heart_rate_data();
      break;
    case HealthEventMovementUpdate:
      if (s_steps_count == NO_STEPS_READING) changed = update_steps_data();
      break;
    case HealthEventHeartRateUpdate:
      if (s_heart_rate_bpm == NO_HEART_RATE_READING) changed = update_heart_rate_data();
      break;
    default:
      return;
  }
  if (changed) {
    layer_mark_dirty(s_canvas_layer);
  }
}

// ============================================================================
// Time handling
// ============================================================================

// Kicks off the minute row's glitch on every tick (MINUTE_UNIT fires
// exactly once per minute change, so every tick_handler call is a real
// minute change) and the hour row's alongside it only when the hour also
// rolled over (tm_min == 0, the same signal request_weather_update already
// uses below). No-ops entirely when animations are turned off in Settings
// (see s_animations_enabled/inbox_received_callback) -- the steps then
// simply never leave -1, so draw_time always takes its plain, non-glitchy
// path.
static void start_time_animation(bool new_hour) {
  if (!animations_active()) return;
  s_minutes_glitch_step = 0;
  if (new_hour) {
    s_hours_glitch_step = 0;
  }
  ensure_anim_frame_timer();
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_steps_data();
  update_heart_rate_data();
  update_battery_data();
  start_time_animation(tick_time->tm_min == 0);
  layer_mark_dirty(s_canvas_layer);
  if (tick_time->tm_min == 0) {
    request_weather_update();
  }
}

// ============================================================================
// Window lifecycle
// ============================================================================

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

#ifdef PBL_PLATFORM_GABBRO
  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_70));
#else
  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_56));
#endif
  s_badge_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_14));

  // Needs s_time_font loaded above -- see narrow_badge_column_center_x.
  compute_narrow_badge_column_centers(bounds);

  // Indices must match weather.js's ICON_SUNNY..ICON_HEAVY_SNOW ordering.
  uint32_t weather_resource_ids[WEATHER_ICON_COUNT] = {
    RESOURCE_ID_IMAGE_WEATHER_SUNNY,
    RESOURCE_ID_IMAGE_WEATHER_PARTLY_CLOUDY,
    RESOURCE_ID_IMAGE_WEATHER_CLOUDY,
    RESOURCE_ID_IMAGE_WEATHER_GENERIC,
    RESOURCE_ID_IMAGE_WEATHER_LIGHT_RAIN,
    RESOURCE_ID_IMAGE_WEATHER_HEAVY_RAIN,
    RESOURCE_ID_IMAGE_WEATHER_LIGHT_SNOW,
    RESOURCE_ID_IMAGE_WEATHER_HEAVY_SNOW,
  };
  for (int i = 0; i < WEATHER_ICON_COUNT; i++) {
    s_weather_icon_images[i] = gdraw_command_image_create_with_resource(weather_resource_ids[i]);
  }
  s_steps_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_STEPS_ICON);
  s_heart_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_HEART_ICON);
  s_feels_like_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_FEELS_LIKE_ICON);
  s_sunrise_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_SUNRISE_ICON);
  s_sunset_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_SUNSET_ICON);
  s_high_low_icon_image = gdraw_command_image_create_with_resource(RESOURCE_ID_IMAGE_HIGH_LOW_ICON);

  // Order must match BATTERY_ICON_LEVELS.
  uint32_t battery_resource_ids[BATTERY_ICON_LEVEL_COUNT] = {
    RESOURCE_ID_IMAGE_BATTERY_ICON_10,
    RESOURCE_ID_IMAGE_BATTERY_ICON_25,
    RESOURCE_ID_IMAGE_BATTERY_ICON_50,
    RESOURCE_ID_IMAGE_BATTERY_ICON_75,
    RESOURCE_ID_IMAGE_BATTERY_ICON_100,
  };
  for (int i = 0; i < BATTERY_ICON_LEVEL_COUNT; i++) {
    s_battery_icon_bitmaps[i] = gbitmap_create_with_resource(battery_resource_ids[i]);
  }
  s_battery_icon_charging_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_BATTERY_ICON_CHARGING);
  retint_icons(s_color_background, s_color_text);

  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
}

static void main_window_unload(Window *window) {
  cancel_anim_frame_timer();
  cancel_all_weather_anim_timers();
  layer_destroy(s_canvas_layer);
  for (int i = 0; i < WEATHER_ICON_COUNT; i++) {
    gdraw_command_image_destroy(s_weather_icon_images[i]);
  }
  gdraw_command_image_destroy(s_steps_icon_image);
  gdraw_command_image_destroy(s_heart_icon_image);
  gdraw_command_image_destroy(s_feels_like_icon_image);
  gdraw_command_image_destroy(s_sunrise_icon_image);
  gdraw_command_image_destroy(s_sunset_icon_image);
  gdraw_command_image_destroy(s_high_low_icon_image);
  for (int i = 0; i < BATTERY_ICON_LEVEL_COUNT; i++) {
    gbitmap_destroy(s_battery_icon_bitmaps[i]);
  }
  gbitmap_destroy(s_battery_icon_charging_bitmap);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_badge_font);
}

// Restores each setting inbox_received_callback previously persist_write_*d
// (see the PERSIST_KEY_* enum), leaving the hardcoded defaults above in
// place for any key that's never been saved (first-ever launch, or a
// setting the user hasn't touched yet). Called from init(), before the
// window is created, so main_window_load's first draw already reflects the
// restored values instead of a hardcoded default that then flickers to the
// real one once the phone gets around to resending it.
static void load_persisted_settings() {
  if (persist_exists(PERSIST_KEY_TOP_SLOT)) {
    s_top_slot = (SlotType)persist_read_int(PERSIST_KEY_TOP_SLOT);
  }
  if (persist_exists(PERSIST_KEY_BOTTOM_SLOT)) {
    s_bottom_slot = (SlotType)persist_read_int(PERSIST_KEY_BOTTOM_SLOT);
  }
  if (persist_exists(PERSIST_KEY_LEFT_SLOT)) {
    s_left_slot = (SlotType)persist_read_int(PERSIST_KEY_LEFT_SLOT);
  }
  if (persist_exists(PERSIST_KEY_RIGHT_SLOT)) {
    s_right_slot = (SlotType)persist_read_int(PERSIST_KEY_RIGHT_SLOT);
  }
  if (persist_exists(PERSIST_KEY_USE_FAHRENHEIT)) {
    s_use_fahrenheit = persist_read_bool(PERSIST_KEY_USE_FAHRENHEIT);
  }
  if (persist_exists(PERSIST_KEY_USE_24H_TIME)) {
    s_use_24h_time = persist_read_bool(PERSIST_KEY_USE_24H_TIME);
  }
  if (persist_exists(PERSIST_KEY_ANIMATIONS_ENABLED)) {
    s_animations_enabled = persist_read_bool(PERSIST_KEY_ANIMATIONS_ENABLED);
  }
  if (persist_exists(PERSIST_KEY_PAUSE_ANIMATIONS_ASLEEP)) {
    s_pause_animations_asleep = persist_read_bool(PERSIST_KEY_PAUSE_ANIMATIONS_ASLEEP);
  }
  // Stored as the same raw hex int Clay's color tuples send (see
  // inbox_received_callback) so GColorFromHEX is the one place that
  // converts it, whether the value just arrived over AppMessage or was
  // read back from persistent storage.
  if (persist_exists(PERSIST_KEY_COLOR_BACKGROUND)) {
    s_color_background = GColorFromHEX(persist_read_int(PERSIST_KEY_COLOR_BACKGROUND));
  }
  if (persist_exists(PERSIST_KEY_COLOR_TEXT)) {
    s_color_text = GColorFromHEX(persist_read_int(PERSIST_KEY_COLOR_TEXT));
  }
  if (persist_exists(PERSIST_KEY_COLOR_ACCENT)) {
    s_color_accent = GColorFromHEX(persist_read_int(PERSIST_KEY_COLOR_ACCENT));
  }
  // Last weather reading -- shown immediately on relaunch (instead of ".."
  // until a reply lands) and used by weather_cache_is_fresh to decide
  // whether init() needs to ask for a new one. Assigned directly, not via
  // start_weather_animation, so a relaunch doesn't replay the icon's
  // transition for a reading that hasn't changed.
  if (persist_exists(PERSIST_KEY_WEATHER_TEMP) &&
      persist_exists(PERSIST_KEY_WEATHER_FETCHED_AT)) {
    s_weather_temp = persist_read_int(PERSIST_KEY_WEATHER_TEMP);
    s_weather_fetched_at = (time_t)persist_read_int(PERSIST_KEY_WEATHER_FETCHED_AT);
    s_weather_is_fahrenheit = persist_read_bool(PERSIST_KEY_WEATHER_FAHRENHEIT);
  }
  if (persist_exists(PERSIST_KEY_WEATHER_FEELS_LIKE)) {
    s_weather_feels_like = persist_read_int(PERSIST_KEY_WEATHER_FEELS_LIKE);
  }
  if (persist_exists(PERSIST_KEY_SUNRISE_NEXT) && persist_exists(PERSIST_KEY_SUNSET_NEXT)) {
    s_next_sunrise = (time_t)persist_read_int(PERSIST_KEY_SUNRISE_NEXT);
    s_next_sunset = (time_t)persist_read_int(PERSIST_KEY_SUNSET_NEXT);
    s_sun_times_received = true;
  }
  if (persist_exists(PERSIST_KEY_WEATHER_HIGH) && persist_exists(PERSIST_KEY_WEATHER_LOW)) {
    s_weather_high = persist_read_int(PERSIST_KEY_WEATHER_HIGH);
    s_weather_low = persist_read_int(PERSIST_KEY_WEATHER_LOW);
  }
  if (persist_exists(PERSIST_KEY_WEATHER_ICON)) {
    int index = persist_read_int(PERSIST_KEY_WEATHER_ICON);
    if (index >= 0 && index < WEATHER_ICON_COUNT) {
      s_weather_icon_index = index;
    }
  }
}

// A reading in the current unit, received within WEATHER_CACHE_MAX_AGE_S.
// A negative age (watch clock moved backwards) counts as stale.
static bool weather_cache_is_fresh(void) {
  if (s_weather_temp == NO_TEMP_READING) return false;
  // A cache saved before the Feels like slot existed has no feels-like
  // value -- treat it as stale so the first launch after upgrading fetches
  // one instead of showing ".." for up to an hour.
  if (s_weather_feels_like == NO_TEMP_READING) return false;
  // Same upgrade reasoning for caches saved before Sunrise/sunset existed.
  if (!s_sun_times_received) return false;
  if (s_weather_high == NO_TEMP_READING || s_weather_low == NO_TEMP_READING) return false;
  if (s_weather_is_fahrenheit != s_use_fahrenheit) return false;
  time_t age = time(NULL) - s_weather_fetched_at;
  return age >= 0 && age < WEATHER_CACHE_MAX_AGE_S;
}

static void init() {
  // Seeds draw_glitch_row's rand() calls -- doesn't need to be
  // cryptographically random, just different from one launch to the next.
  srand((unsigned int)time(NULL));

  // Light preset defaults (see custom-clay.js); overridden by
  // load_persisted_settings() below if a prior save exists, or by
  // inbox_received_callback once Clay sends real values otherwise.
  s_color_background = GColorWhite;
  s_color_text = GColorBlack;
  s_color_accent = GColorFromRGB(0, 85, 170);
  load_persisted_settings();

  s_main_window = window_create();
  window_set_background_color(s_main_window, s_color_background);
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload,
  });
  window_stack_push(s_main_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);

  app_message_register_inbox_received(inbox_received_callback);
  app_message_register_inbox_dropped(inbox_dropped_callback);
  app_message_register_outbox_failed(outbox_failed_callback);
  app_message_open(128, 128);

  if (!weather_cache_is_fresh()) {
    request_weather_update();
  }

  health_service_events_subscribe(health_handler, NULL);
  update_steps_data();
  update_heart_rate_data();

  battery_state_service_subscribe(battery_handler);
  update_battery_data();
}

static void deinit() {
  health_service_events_unsubscribe();
  battery_state_service_unsubscribe();
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}

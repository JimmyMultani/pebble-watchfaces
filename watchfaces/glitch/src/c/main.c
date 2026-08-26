#include <pebble.h>
#include <stdlib.h>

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
#define WEATHER_ICON_COUNT 8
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
// whether anything changed. Same timer-firing budget/free-first-frame
// convention as TIME_ANIM_STEP_COUNT above.
#define HEART_PULSE_STEP_COUNT 4
#define HEART_PULSE_INTERVAL_MS 70
// Sunny weather icon "rays grow in" -- weather-sunny.pdc's 8 individual ray
// commands (see WEATHER_SUNNY_RAYS) are animated independently of its disc
// command, unlike every scale/slide transition considered for the other
// weather icons: the rays extend from collapsed-at-the-disc out to their
// real resting length whenever the weather icon changes *to* sunny (see
// inbox_received_callback). The remaining weather icons still swap
// instantly until they get their own dedicated animations (issue #58) --
// see WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT below for the first of those.
// Same timer-firing budget/free-first-frame convention as
// HEART_PULSE_STEP_COUNT, just a longer budget -- a grow-out/grow-in/grow-
// out bounce (see WEATHER_RAY_GROW_PERCENT) reads better with more room to
// overshoot and settle than a single grow would.
#define WEATHER_ICON_INDEX_SUNNY 0
#define WEATHER_RAY_GROW_STEP_COUNT 5
#define WEATHER_RAY_GROW_INTERVAL_MS 100
// Partly-cloudy weather icon "rays shrink back as cloud scales in" --
// weather-partly-cloudy.pdc's 4 real sun rays start overextended and
// contract back to resting length on the same timeline that its cloud
// (outline + a small shading detail line, see
// WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL) scales up from a shrunk copy to full
// size, anchored on the cloud's own bounding-box center. One shared step
// drives both tables (see s_weather_partly_cloudy_anim_step) rather than
// two independent animations, so the rays (receding) and the cloud
// (arriving) always move together rather than competing for attention --
// unlike sunny, where only the rays move.
#define WEATHER_ICON_INDEX_PARTLY_CLOUDY 1
#define WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT 5
#define WEATHER_PARTLY_CLOUDY_ANIM_INTERVAL_MS 90
// Light-rain weather icon "drops fall from behind the cloud, staggered by
// row" -- weather-light-rain.pdc's 4 free-floating drop commands (see
// WEATHER_LIGHT_RAIN_DROPS) split into two rows by the icon's own geometry:
// the near row (closer to the cloud) and the far row (lower, farther out).
// Each drop is a rigid segment that translates straight down from a
// position tucked up inside the cloud's silhouette to its real resting
// spot (no length change, no overshoot) -- and it's genuinely covered by
// the cloud while overlapping it, not just positioned there: this icon's
// .pdc command order was swapped (drops first, cloud outline/detail last
// -- see resources/images/THIRD_PARTY_NOTICES.md for the byte-level
// reorder, same technique already used on heart-icon.pdc) so the cloud
// paints over the drops in the region they share, the same way Pebble's
// GDrawCommandImage always draws its command list in order with no
// separate z-index. Stroke color still swaps to GColorClear (same trick
// draw_icon_in_rect uses for the heart icon's pulse stroke) for the very
// first hidden frame, before any on-screen position exists yet to be
// covered by anything. The near row starts moving on the free first
// frame's *next* firing and falls straight to rest; the far row stays
// tucked behind the cloud WEATHER_LIGHT_RAIN_ROW_B_DELAY steps longer,
// then falls the same way -- one shared step counter/timer drives both
// rows (each row's own local step is just the shared step minus its
// delay), matching the one-concern-one-timer convention.
#define WEATHER_ICON_INDEX_LIGHT_RAIN 4
#define WEATHER_LIGHT_RAIN_ANIM_STEP_COUNT 7
#define WEATHER_LIGHT_RAIN_ANIM_INTERVAL_MS 90
#define WEATHER_LIGHT_RAIN_ROW_B_DELAY 2
// Heavy-rain weather icon -- same "fall from behind the cloud, staggered by
// row" mechanic as light-rain (see WEATHER_ICON_INDEX_LIGHT_RAIN above),
// applied to weather-heavy-rain.pdc's 4 diagonal streak commands instead of
// vertical drops. Its cloud silhouette and the gap to its falling elements
// are identical to light-rain's (bottom edge at y=12, streaks/drops start
// at y=15), so the same fall offset, percent table, row delay, and step
// count all carry over unchanged (see WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_Y
// and WEATHER_HEAVY_RAIN_STREAK_FALL_PERCENT). The one real difference:
// every streak in this icon leans at the same 1:4 (x:y) slope rather than
// running straight down, so each streak's rigid translate moves along X
// *and* Y in that ratio (see WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_X)
// instead of straight down, arriving along the rain's own line rather than
// cutting across it. Rows are grouped by the icon's own geometry too, just
// a different axis than light-rain's near/far depth split: the two long
// streaks (left) fall first, the two short streaks (right) fall
// WEATHER_HEAVY_RAIN_ROW_B_DELAY steps later. Same command-order reorder
// (streaks first, cloud/detail last -- see
// resources/images/THIRD_PARTY_NOTICES.md) for genuine occlusion while a
// streak is still tucked up inside the cloud's silhouette.
#define WEATHER_ICON_INDEX_HEAVY_RAIN 5
#define WEATHER_HEAVY_RAIN_ANIM_STEP_COUNT 7
#define WEATHER_HEAVY_RAIN_ANIM_INTERVAL_MS 90
#define WEATHER_HEAVY_RAIN_ROW_B_DELAY 2
// Light-snow weather icon -- same "fall from behind the cloud, staggered by
// row" mechanic as light-rain/heavy-rain (see WEATHER_ICON_INDEX_LIGHT_RAIN
// above), applied to weather-light-snow.pdc's 2 flake marks. Its cloud
// silhouette and the gap to its falling elements are identical to both rain
// icons' (bottom edge at y=12, flakes start at y=15), so the same fall
// offset, percent table, row delay, and step count all carry over unchanged
// (see WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX and
// WEATHER_LIGHT_SNOW_FLAKE_FALL_PERCENT). Two real differences from the rain
// icons: each flake is a "+" cross built from *two* commands (a vertical
// stroke and a horizontal stroke sharing a center) that must translate
// together as one rigid unit, not a single line (see
// WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX); and since the cross has no lean
// like heavy-rain's streaks, the vertical ease is paired with a small
// horizontal sway (see WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX) so each flake
// wanders down instead of dropping in a straight line, landing centered on
// its resting mark by the time it settles. Rows are grouped one flake per
// row by the icon's own layout: the upper flake (closer to the cloud) falls
// first, the lower flake falls WEATHER_LIGHT_SNOW_ROW_B_DELAY steps later.
// Same command-order reorder (flakes first, cloud/detail last -- see
// resources/images/THIRD_PARTY_NOTICES.md) for genuine occlusion while a
// flake is still tucked up inside the cloud's silhouette.
#define WEATHER_ICON_INDEX_LIGHT_SNOW 6
#define WEATHER_LIGHT_SNOW_ANIM_STEP_COUNT 7
#define WEATHER_LIGHT_SNOW_ANIM_INTERVAL_MS 90
#define WEATHER_LIGHT_SNOW_ROW_B_DELAY 2
// Heavy-snow weather icon -- same mechanic as light-snow (see
// WEATHER_ICON_INDEX_LIGHT_SNOW above): "+" cross flakes, each two rigid
// commands, vertical ease plus the same small horizontal sway. Its cloud
// silhouette and gap are identical too (bottom edge y=12, flakes start
// y=15), so the fall offset, percent table, and per-row step count all
// carry over unchanged. The real difference is 3 flakes, not 2, laid out
// left/middle/right rather than upper/lower -- so instead of light-snow's
// single 2-step row delay, this is a 3-wave left-to-right cascade: left
// falls first, middle WEATHER_HEAVY_SNOW_ROW_B_DELAY steps later, right
// WEATHER_HEAVY_SNOW_ROW_C_DELAY steps later still. Same command-order
// reorder (flakes first, cloud/detail last -- see
// resources/images/THIRD_PARTY_NOTICES.md) for genuine occlusion.
#define WEATHER_ICON_INDEX_HEAVY_SNOW 7
#define WEATHER_HEAVY_SNOW_ANIM_STEP_COUNT 9
#define WEATHER_HEAVY_SNOW_ANIM_INTERVAL_MS 90
#define WEATHER_HEAVY_SNOW_ROW_B_DELAY 2
#define WEATHER_HEAVY_SNOW_ROW_C_DELAY 4
// Cloudy weather icon "lobes drift in from opposite corners" -- unlike
// every other weather icon animated so far, weather-cloudy.pdc has nothing
// falling past a cloud: it's just two overlapping closed cloud silhouettes,
// a smaller back lobe (upper-right) and a larger front lobe (lower-left),
// each with its own small detail line baked on (see
// WEATHER_CLOUDY_BACK_OUTLINE/WEATHER_CLOUDY_FRONT_OUTLINE). The two lobes
// never share a y-range even mid-animation, so unlike the rain/snow icons
// there's no draw-order reorder needed for occlusion (see
// resources/images/THIRD_PARTY_NOTICES.md, which doesn't list
// weather-cloudy.pdc for that reason). Same fall-in percent table as the
// rain icons (WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT, reused directly, same
// convention as heavy-snow reusing light-snow's tables) and the same
// max-delay+fall-steps+2 step-count formula, but applied along a diagonal
// instead of straight down: the back lobe starts offset up-and-right of
// its resting spot and the front lobe starts offset down-and-left, each
// closing that offset to 0 as it "arrives" -- reading as two cloud masses
// rolling in from opposite directions to merge, back lobe leading, front
// lobe starting WEATHER_CLOUDY_LOBE_B_DELAY steps behind.
#define WEATHER_ICON_INDEX_CLOUDY 2
#define WEATHER_CLOUDY_ANIM_STEP_COUNT 7
#define WEATHER_CLOUDY_ANIM_INTERVAL_MS 90
#define WEATHER_CLOUDY_LOBE_B_DELAY 2
#define WEATHER_CLOUDY_LOBE_DRIFT_OFFSET_PX 5
// Generic weather icon "rays bounce, marks fall from behind the cloud" --
// the last of the 8 icons (issue #58), and the only one that combines two
// already-shipped mechanics rather than inventing a new one.
// weather-generic.pdc's 2 sun rays (partly covered by the cloud, same
// occlusion as the sun disc itself -- see the weather-generic note on
// retint_pdc_command above) bounce out using sunny's own
// WEATHER_RAY_GROW_PERCENT table verbatim (see WEATHER_GENERIC_RAY_PERCENT,
// which just holds at 100/rest for the extra steps past that table's own
// length). Its 3 tiny drizzle marks (left/mid/right, under the cloud)
// cascade in using heavy-snow's own 3-wave delay split
// (WEATHER_HEAVY_SNOW_ROW_B_DELAY/_C_DELAY) and the rain/snow fall-in
// percent table (WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT/_STEP_COUNT/
// _OFFSET_PX) -- all reused directly, not redefined. One shared step
// counter drives both (see s_weather_generic_anim_step), same "one clock,
// multiple tables" convention as partly-cloudy's rays+cloud, sized to the
// marks' longer 9-step cascade. Unlike every rain/snow icon, this icon's
// default document order already put the marks *after* the cloud (marks
// are the icon's own trailing detail, not its main subject) -- so its
// .pdc command order was swapped the same way (marks first, cloud/detail
// last) purely to get the same genuine tucked-behind-the-cloud occlusion
// while a mark is still mid-fall (see resources/images/
// THIRD_PARTY_NOTICES.md). The sun disc and rays keep their original
// position relative to the cloud (still before it), so the existing
// sun-partly-covered-by-cloud look at rest is unaffected.
#define WEATHER_ICON_INDEX_GENERIC 3
#define WEATHER_GENERIC_ANIM_STEP_COUNT 9
#define WEATHER_GENERIC_ANIM_INTERVAL_MS 90
#define DATE_ROW_HEIGHT 14
#define SLOT_TEXT_LEN 24
// Icon-to-text gap for any complication rendered as icon+text (Heart/Steps/
// Battery/Weather -- see get_slot_content), shared across both orientations
// a complication can land in depending on slot assignment: narrow
// (left/right, icon stacked above text -- draw_narrow_badge) and wide
// (top/bottom, icon beside text -- draw_wide_row). Two separate values, not
// one, because the two layouts read differently at the same gap -- narrow's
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
};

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
static int s_weather_icon_index = 0;
static int32_t s_steps_count = NO_STEPS_READING;
static int32_t s_heart_rate_bpm = NO_HEART_RATE_READING;
static uint8_t s_battery_percent = 100;
static bool s_battery_charging = false;
// -1 = at rest (draw_time draws normally); 0..TIME_ANIM_STEP_COUNT-1 = mid-
// glitch; reset to -1 the instant the settle frame (step ==
// TIME_ANIM_STEP_COUNT) has been drawn -- see time_anim_timer_callback.
// Gated behind s_animations_enabled: start_time_animation checks it before
// ever setting either away from -1, and inbox_received_callback forces both
// back to -1 (and cancels any in-flight timer) the moment the setting is
// switched off, so a glitch can't get stuck mid-animation on the display.
static int s_hours_glitch_step = -1;
static int s_minutes_glitch_step = -1;
static AppTimer *s_time_anim_timer = NULL;
static bool s_animations_enabled = true;
// -1 = at rest (draw_icon_in_rect draws the heart icon at its native size);
// 0..HEART_PULSE_STEP_COUNT-1 = mid-pulse, indexing
// HEART_PULSE_SCALE_PERCENT. Same disable/reset handling as the glitch
// steps above -- see inbox_received_callback.
static int s_heart_pulse_step = -1;
static AppTimer *s_heart_anim_timer = NULL;
// Suppresses the pulse on the very first heart-rate reading after launch --
// there's no prior displayed value to have "changed" from yet. See
// update_heart_rate_data.
static bool s_heart_rate_initialized = false;
// -1 = at rest (draw_icon_in_rect leaves every ray at its real resting
// length); 0..WEATHER_RAY_GROW_STEP_COUNT-1 = mid-grow, indexing
// WEATHER_RAY_GROW_PERCENT. Same disable/reset handling as the heart pulse
// step above -- see inbox_received_callback. No "first reading" suppression
// needed here the way s_heart_rate_initialized suppresses heart's pulse --
// s_weather_icon_index already defaults to WEATHER_ICON_INDEX_SUNNY (0), so
// a launch-time icon that's already sunny naturally reads as "unchanged"
// the first time real weather data confirms it.
static int s_weather_ray_grow_step = -1;
static AppTimer *s_weather_anim_timer = NULL;
// -1 = at rest (draw_icon_in_rect leaves every ray/cloud point at native
// rest geometry); 0..WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT-1 = mid-
// animation, indexing WEATHER_PARTLY_CLOUDY_RAY_PERCENT /
// WEATHER_PARTLY_CLOUDY_CLOUD_PERCENT together -- one shared step drives
// both tables since rays and cloud move on the same single-phase timeline
// (see draw_icon_in_rect). Same disable/reset handling as the sunny grow
// step above.
static int s_weather_partly_cloudy_anim_step = -1;
static AppTimer *s_weather_partly_cloudy_anim_timer = NULL;
// -1 = at rest (draw_icon_in_rect leaves every drop visible at native rest
// length); 0..WEATHER_LIGHT_RAIN_ANIM_STEP_COUNT-1 = mid-animation, shared
// by both drop rows -- see weather_light_rain_drop_state, which derives
// each row's own local step (and therefore its hidden/visible/percent
// state) from this single counter. Same disable/reset handling as the
// steps above.
static int s_weather_light_rain_anim_step = -1;
static AppTimer *s_weather_light_rain_anim_timer = NULL;
// Mirrors s_weather_light_rain_anim_step/s_weather_light_rain_anim_timer --
// see weather_heavy_rain_streak_state, which derives each row's own local
// step from this single counter the same way.
static int s_weather_heavy_rain_anim_step = -1;
static AppTimer *s_weather_heavy_rain_anim_timer = NULL;
// Mirrors s_weather_light_rain_anim_step/s_weather_light_rain_anim_timer --
// see weather_light_snow_flake_state, which derives each row's own local
// step from this single counter the same way.
static int s_weather_light_snow_anim_step = -1;
static AppTimer *s_weather_light_snow_anim_timer = NULL;
static int s_weather_heavy_snow_anim_step = -1;
static AppTimer *s_weather_heavy_snow_anim_timer = NULL;
// Mirrors s_weather_light_rain_anim_step/s_weather_light_rain_anim_timer --
// see weather_cloudy_lobe_state, which derives each lobe's own local step
// from this single counter the same way.
static int s_weather_cloudy_anim_step = -1;
static AppTimer *s_weather_cloudy_anim_timer = NULL;
// Drives both weather_generic_ray_percent (bounce) and
// weather_generic_mark_state (fall cascade) -- see the
// WEATHER_ICON_INDEX_GENERIC comment above for why one shared counter runs
// both, same convention as s_weather_partly_cloudy_anim_step.
static int s_weather_generic_anim_step = -1;
static AppTimer *s_weather_generic_anim_timer = NULL;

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
// the last step drawn before the final timer firing resets back to -1/100%
// -- see heart_anim_timer_callback). A grow-then-settle swell -- the settle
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

// weather-sunny.pdc's command list is [0]=disc, [1..8]=8 individual 2-point
// ray lines, each running from a point close to the disc ("inner") out to
// the icon's edge ("outer") -- decoded directly from the .pdc's own point
// data, not eyeballed. Only the outer point of each ray is ever animated
// (see draw_icon_in_rect); the inner point is left exactly as loaded, which
// is what keeps every ray's own rest position exactly matching the source
// art instead of drifting through repeated reads of a mutated point.
// svg2pdc.py doesn't preserve a consistent point order between rays (most
// rays store outer at point index 0, but one -- WEATHER_SUNNY_RAY_OUTER_IDX
// index 6 -- stores it at index 1), so that index is tracked per ray rather
// than assumed.
#define WEATHER_SUNNY_RAY_COUNT 8
#define WEATHER_SUNNY_RAY_FIRST_COMMAND_INDEX 1
typedef struct {
  GPoint inner;
  GPoint outer;
} RayPoints;
static const RayPoints WEATHER_SUNNY_RAYS[WEATHER_SUNNY_RAY_COUNT] = {
  { {12, 3}, {12, 1} },
  { {12, 21}, {12, 24} },
  { {5, 19}, {1, 23} },
  { {5, 5}, {3, 3} },
  { {19, 19}, {23, 23} },
  { {19, 5}, {21, 3} },
  { {3, 12}, {1, 12} },
  { {21, 12}, {23, 12} },
};
static const uint8_t WEATHER_SUNNY_RAY_OUTER_IDX[WEATHER_SUNNY_RAY_COUNT] = {
  0, 0, 0, 0, 0, 0, 1, 0,
};

// Percent grown (0 = collapsed flush against the disc, 100 = full resting
// length, >100 = overshoots past the ray's real resting length) for each
// grow step -- step 0 is the free first frame (see
// WEATHER_RAY_GROW_STEP_COUNT), 100 is implicit/at-rest so it needs no
// table entry, same convention as HEART_PULSE_SCALE_PERCENT. Reads as three
// phases: grow out past rest (0 -> 70 -> 135), grow back in below rest
// (135 -> 85), then grow out once more to settle (85 -> 105 -> [implicit
// 100]) -- a bounce rather than a single linear extend.
static const int16_t WEATHER_RAY_GROW_PERCENT[WEATHER_RAY_GROW_STEP_COUNT] = {
  0, 70, 135, 85, 105,
};

static int16_t weather_ray_grow_percent(void) {
  if (s_weather_ray_grow_step < 0 || s_weather_ray_grow_step >= WEATHER_RAY_GROW_STEP_COUNT) {
    return 100;
  }
  return WEATHER_RAY_GROW_PERCENT[s_weather_ray_grow_step];
}

// gdraw_command_get_point/set_point expose a precise-path command's points
// in the PDC pipeline's own raw 1/8-pixel fixed-point encoding, not plain
// pixel coordinates -- confirmed at runtime by reading back the sunny
// icon's own untouched disc point (loaded value (10,6) reads back as
// (76,44); 76 == 10*8-4, 44 == 6*8-4, matching svg2pdc.py's own
// to_precise_coord/round((v-0.5)*8) exactly). Every weather-icon geometry
// table below (sunny's and partly-cloudy's) is kept in plain, human-
// readable pixel units for clarity; every point actually written back via
// gdraw_command_set_point has to be converted through this first, or it
// lands compressed near the icon's origin instead of where it's supposed
// to be. Shared across icons since the encoding is a PDC pipeline property,
// not something specific to any one icon's art.
static int16_t weather_precise_coord(int16_t whole_pixel) {
  return (int16_t)(whole_pixel * 8 - 4);
}

// weather-partly-cloudy.pdc's 4 real sun rays (command indices 1, 2, 5, 6)
// -- decoded directly from the .pdc's own point data. Command index 4 also
// looks like a ray at first glance (a 2-point open stroke), but its first
// point, (6,16), is an exact vertex of the cloud outline command (index 3)
// itself, and its second point, (9,19), lands well inside the cloud's
// body -- it's a shading/detail line drawn on the cloud, not a ray, so
// it's grouped with the cloud geometry below instead (see
// WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL).
#define WEATHER_PARTLY_CLOUDY_RAY_COUNT 4
static const uint8_t WEATHER_PARTLY_CLOUDY_RAY_COMMAND_IDX[WEATHER_PARTLY_CLOUDY_RAY_COUNT] = {
  1, 2, 5, 6,
};
static const RayPoints WEATHER_PARTLY_CLOUDY_RAYS[WEATHER_PARTLY_CLOUDY_RAY_COUNT] = {
  { {9, 3}, {7, 1} },
  { {20, 3}, {22, 1} },
  { {21, 8}, {24, 8} },
  { {8, 8}, {5, 8} },
};
// Same svg2pdc.py point-order quirk as WEATHER_SUNNY_RAY_OUTER_IDX -- most
// rays store outer at point index 0, but the right-hand ray (command index
// 5) stores it at index 1.
static const uint8_t WEATHER_PARTLY_CLOUDY_RAY_OUTER_IDX[WEATHER_PARTLY_CLOUDY_RAY_COUNT] = {
  0, 0, 1, 0,
};

// weather-partly-cloudy.pdc's cloud outline (command index 3, 13 points,
// closed) and its detail/shading line (command index 4, 2 points, see
// WEATHER_PARTLY_CLOUDY_RAY_COUNT above) -- decoded directly from the
// .pdc's own point data. Kept as constant rest geometry, never read back
// from the live mutable command, for the same reason WEATHER_SUNNY_RAYS
// keeps each ray's inner point untouched: computing every scaled point
// from a fixed rest value, rather than from whatever the command's point
// currently holds, is what keeps the icon's rest state exactly matching
// the source art instead of drifting through repeated reads of an
// already-mutated point.
#define WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE_COMMAND_IDX 3
#define WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE_COUNT 13
static const GPoint WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE[WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE_COUNT] = {
  {22, 24}, {24, 22}, {24, 18}, {22, 16}, {16, 16}, {13, 13}, {9, 13},
  {6, 16}, {3, 16}, {1, 18}, {1, 22}, {3, 24}, {22, 24},
};
#define WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL_COMMAND_IDX 4
#define WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL_COUNT 2
static const GPoint WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL[WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL_COUNT] = {
  {6, 16}, {9, 19},
};
// Rounded bounding-box center of the outline+detail points above --
// (1,13)-(24,24) -> (12.5,18.5), rounded to a whole pixel -- the anchor
// every cloud point scales toward/away from. The half-pixel rounding is
// imperceptible at this icon's 25x25 size, so there's no need for the
// fractional-pixel math a mathematically exact center would require.
static const GPoint WEATHER_PARTLY_CLOUDY_CLOUD_ANCHOR = { 13, 19 };

// Percent-extended (>100 overshoots past resting length) for each ray
// step, and percent-of-full-size for the cloud scaling in over the same
// steps -- see s_weather_partly_cloudy_anim_step. Rays start overextended
// and settle down to rest; the cloud starts shrunk and grows up to rest,
// on the same timeline, so both read as "coming to rest" simultaneously.
// Neither table needs a final 100 entry -- same convention as
// WEATHER_RAY_GROW_PERCENT/HEART_PULSE_SCALE_PERCENT, where the step
// index reaching the table's own length is what triggers the implicit
// rest value.
static const int16_t WEATHER_PARTLY_CLOUDY_RAY_PERCENT[WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT] = {
  150, 128, 112, 104, 101,
};
static const int16_t WEATHER_PARTLY_CLOUDY_CLOUD_PERCENT[WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT] = {
  30, 50, 70, 85, 95,
};

static int16_t weather_partly_cloudy_ray_percent(void) {
  if (s_weather_partly_cloudy_anim_step < 0 ||
      s_weather_partly_cloudy_anim_step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_PARTLY_CLOUDY_RAY_PERCENT[s_weather_partly_cloudy_anim_step];
}

static int16_t weather_partly_cloudy_cloud_percent(void) {
  if (s_weather_partly_cloudy_anim_step < 0 ||
      s_weather_partly_cloudy_anim_step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_PARTLY_CLOUDY_CLOUD_PERCENT[s_weather_partly_cloudy_anim_step];
}

// Shared by both the cloud outline and its detail line (see
// draw_icon_in_rect) -- the two commands' point counts differ (13 vs 2)
// but the per-point scale-toward-WEATHER_PARTLY_CLOUDY_CLOUD_ANCHOR math is
// identical, so it isn't duplicated per command.
static void weather_partly_cloudy_scale_command(GDrawCommand *command,
                                                 const GPoint *rest_points,
                                                 int point_count,
                                                 int16_t percent) {
  if (!command) return;
  GPoint anchor = WEATHER_PARTLY_CLOUDY_CLOUD_ANCHOR;
  for (int i = 0; i < point_count; i++) {
    GPoint rest = rest_points[i];
    GPoint scaled = {
      .x = weather_precise_coord((int16_t)(anchor.x + (rest.x - anchor.x) * percent / 100)),
      .y = weather_precise_coord((int16_t)(anchor.y + (rest.y - anchor.y) * percent / 100)),
    };
    gdraw_command_set_point(command, i, scaled);
  }
}

// weather-light-rain.pdc's 4 free-floating drop commands -- now command
// indices 0-3 after the byte-level reorder (see
// resources/images/THIRD_PARTY_NOTICES.md); the cloud outline moved to
// index 4 and its shading detail line (attached to a cloud vertex, same
// role as WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL) to index 5 -- neither is
// touched here. Geometry decoded directly from the .pdc's own point data
// and unaffected by the reorder. Each drop's outer (away from the cloud,
// larger y) point is always stored at point index 0 and its inner (near
// the cloud, smaller y) point at index 1 -- unlike
// WEATHER_SUNNY_RAY_OUTER_IDX/WEATHER_PARTLY_CLOUDY_RAY_OUTER_IDX,
// svg2pdc.py happened to keep this order consistent across all 4 drops, so
// no per-drop index table is needed. Drops 0-1 are the near row (sits
// right at the cloud's edge, y15-18); drops 2-3 are the far row (lower and
// farther out, y18-24) -- the icon's own layout, not an arbitrary split
// (see WEATHER_LIGHT_RAIN_ROW_B_DELAY).
#define WEATHER_LIGHT_RAIN_DROP_COUNT 4
static const uint8_t WEATHER_LIGHT_RAIN_DROP_COMMAND_IDX[WEATHER_LIGHT_RAIN_DROP_COUNT] = {
  0, 1, 2, 3,
};
static const RayPoints WEATHER_LIGHT_RAIN_DROPS[WEATHER_LIGHT_RAIN_DROP_COUNT] = {
  { {14, 15}, {14, 18} },
  { {4, 15}, {4, 18} },
  { {9, 18}, {9, 21} },
  { {4, 21}, {4, 24} },
};
// true for the far row (drops 2-3) -- see WEATHER_LIGHT_RAIN_ROW_B_DELAY.
static const bool WEATHER_LIGHT_RAIN_DROP_IS_ROW_B[WEATHER_LIGHT_RAIN_DROP_COUNT] = {
  false, false, true, true,
};

// How far above its resting spot (whole pixels) a drop starts, tucked up
// inside the cloud's silhouette -- see WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT
// below for how that offset closes to 0 as the drop falls.
#define WEATHER_LIGHT_RAIN_DROP_FALL_OFFSET_PX 8
// Percent of the fall distance covered for each row-local step once a drop
// has started falling (step 0 is the hidden step, handled separately below
// -- see weather_light_rain_drop_state) -- a direct ease toward rest, no
// overshoot (unlike WEATHER_RAY_GROW_PERCENT's bounce): this drop is
// translating out from behind the cloud, not growing, so it just needs to
// land cleanly.
#define WEATHER_LIGHT_RAIN_DROP_FALL_STEP_COUNT 3
static const int16_t WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT[WEATHER_LIGHT_RAIN_DROP_FALL_STEP_COUNT] = {
  45, 75, 92,
};

// Derives one drop's hidden/visible state and fall-progress percent (0 =
// still at its starting offset behind the cloud, 100 = at rest) from the
// single shared s_weather_light_rain_anim_step counter -- row B's local
// step is just the shared step minus its delay, so both rows run the
// exact same hidden -> fall -> rest sequence, just offset in time. At rest
// (s_weather_light_rain_anim_step == -1) every drop is simply visible at
// its resting position, same as every other weather icon's idle state.
static void weather_light_rain_drop_state(int drop_index, bool *visible, int16_t *percent) {
  if (s_weather_light_rain_anim_step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = s_weather_light_rain_anim_step -
      (WEATHER_LIGHT_RAIN_DROP_IS_ROW_B[drop_index] ? WEATHER_LIGHT_RAIN_ROW_B_DELAY : 0);
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    return;
  }
  if (local_step > WEATHER_LIGHT_RAIN_DROP_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    return;
  }
  *visible = true;
  *percent = WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT[local_step - 1];
}

// weather-heavy-rain.pdc's 4 free-floating streak commands -- now command
// indices 0-3 after the same byte-level reorder used on
// weather-light-rain.pdc (see resources/images/THIRD_PARTY_NOTICES.md); the
// cloud outline moved to index 4 and its shading detail line to index 5,
// neither touched here. Geometry decoded directly from the .pdc's own point
// data. Each streak's outer (away from the cloud, larger y) point is stored
// at point index 0 and its inner (near the cloud, smaller y) point at index
// 1, same consistent order as WEATHER_LIGHT_RAIN_DROPS. Streaks 0-1 are the
// two long diagonals on the left (WEATHER_HEAVY_RAIN_ROW_B_DELAY's row A);
// streaks 2-3 are the two short diagonals on the right (row B) -- the
// icon's own layout (long/short pairing), not an arbitrary split, same as
// WEATHER_LIGHT_RAIN_DROP_IS_ROW_B.
#define WEATHER_HEAVY_RAIN_STREAK_COUNT 4
static const uint8_t WEATHER_HEAVY_RAIN_STREAK_COMMAND_IDX[WEATHER_HEAVY_RAIN_STREAK_COUNT] = {
  0, 1, 2, 3,
};
static const RayPoints WEATHER_HEAVY_RAIN_STREAKS[WEATHER_HEAVY_RAIN_STREAK_COUNT] = {
  { {4, 15}, {2, 23} },
  { {9, 15}, {7, 23} },
  { {14, 15}, {13, 19} },
  { {19, 15}, {18, 19} },
};
// true for the short-streak row (streaks 2-3) -- see
// WEATHER_HEAVY_RAIN_ROW_B_DELAY.
static const bool WEATHER_HEAVY_RAIN_STREAK_IS_ROW_B[WEATHER_HEAVY_RAIN_STREAK_COUNT] = {
  false, false, true, true,
};

// How far above its resting spot (whole pixels) a streak starts, tucked up
// inside the cloud's silhouette -- same 3px cloud-to-drop gap and same 8px
// choice of tuck depth as WEATHER_LIGHT_RAIN_DROP_FALL_OFFSET_PX. Every
// streak in this icon leans at the same 1:4 (x:y) slope (confirmed from the
// .pdc's own points: e.g. streak 0 runs (2,23)->(4,15), dx=2 over dy=-8),
// so the matching X offset is this Y offset divided by 4, not a second
// independently-tuned constant.
#define WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_Y 8
#define WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_X (WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_Y / 4)
// Same direct-ease-to-rest shape as WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT --
// this streak is translating out from behind the cloud, not growing, so no
// overshoot.
#define WEATHER_HEAVY_RAIN_STREAK_FALL_STEP_COUNT 3
static const int16_t WEATHER_HEAVY_RAIN_STREAK_FALL_PERCENT[WEATHER_HEAVY_RAIN_STREAK_FALL_STEP_COUNT] = {
  45, 75, 92,
};

// Mirrors weather_light_rain_drop_state exactly, just against the heavy-rain
// streak table/row grouping/shared step above.
static void weather_heavy_rain_streak_state(int streak_index, bool *visible, int16_t *percent) {
  if (s_weather_heavy_rain_anim_step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = s_weather_heavy_rain_anim_step -
      (WEATHER_HEAVY_RAIN_STREAK_IS_ROW_B[streak_index] ? WEATHER_HEAVY_RAIN_ROW_B_DELAY : 0);
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    return;
  }
  if (local_step > WEATHER_HEAVY_RAIN_STREAK_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    return;
  }
  *visible = true;
  *percent = WEATHER_HEAVY_RAIN_STREAK_FALL_PERCENT[local_step - 1];
}

// weather-light-snow.pdc's 2 flakes, each a "+" cross built from two
// independent line commands (one vertical stroke, one horizontal stroke
// sharing a center) -- now command indices 0-3 after the same byte-level
// reorder used on weather-light-rain.pdc/weather-heavy-rain.pdc (see
// resources/images/THIRD_PARTY_NOTICES.md); the cloud outline moved to
// index 4 and its shading detail line to index 5, neither touched here.
// Unlike WEATHER_LIGHT_RAIN_DROPS/WEATHER_HEAVY_RAIN_STREAKS, where each
// falling element is exactly one command,
// WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX stores two command indices per
// flake, and both must move together as a single rigid unit. Geometry
// decoded directly from the .pdc's own point data; each line's two points
// are stored in the same order as gdraw_command_set_point's own point
// index (0, 1), not an inner/outer convention -- unlike the rain drops/
// streaks, neither line has a "toward the cloud" end. Flake 0 (upper,
// closer to the cloud, y15-19) is row A; flake 1 (lower, y20-24) is row B
// -- the icon's own layout, not an arbitrary split, same as
// WEATHER_LIGHT_RAIN_DROP_IS_ROW_B.
#define WEATHER_LIGHT_SNOW_FLAKE_COUNT 2
static const uint8_t WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX[WEATHER_LIGHT_SNOW_FLAKE_COUNT][2] = {
  {0, 1},
  {2, 3},
};
typedef struct {
  GPoint p0;
  GPoint p1;
} LinePoints;
static const LinePoints WEATHER_LIGHT_SNOW_FLAKE_LINES[WEATHER_LIGHT_SNOW_FLAKE_COUNT][2] = {
  { // flake 0, centered (5,17)
    { {5, 19}, {5, 15} },
    { {3, 17}, {7, 17} },
  },
  { // flake 1, centered (11,22)
    { {11, 24}, {11, 20} },
    { {9, 22}, {13, 22} },
  },
};
// true for the lower flake (flake 1) -- see WEATHER_LIGHT_SNOW_ROW_B_DELAY.
static const bool WEATHER_LIGHT_SNOW_FLAKE_IS_ROW_B[WEATHER_LIGHT_SNOW_FLAKE_COUNT] = {
  false, true,
};

// How far above its resting spot (whole pixels) a flake starts, tucked up
// inside the cloud's silhouette -- same 3px cloud-to-flake gap and same 8px
// tuck depth as WEATHER_LIGHT_RAIN_DROP_FALL_OFFSET_PX.
#define WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX 8
// Same direct-ease-to-rest shape as WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT.
#define WEATHER_LIGHT_SNOW_FLAKE_FALL_STEP_COUNT 3
static const int16_t WEATHER_LIGHT_SNOW_FLAKE_FALL_PERCENT[WEATHER_LIGHT_SNOW_FLAKE_FALL_STEP_COUNT] = {
  45, 75, 92,
};
// Horizontal sway applied alongside the vertical ease above, indexed by the
// same row-local step (1-based, same indices as
// WEATHER_LIGHT_SNOW_FLAKE_FALL_PERCENT) -- a single soft drift left then
// back right, not proportional to the vertical percent the way shift_y is,
// just a fixed per-step swing that returns to 0 by the last falling step.
// This is the one thing that isn't a straight port of the rain mechanic:
// unlike heavy-rain's streaks, a "+" cross has no lean to travel along, so
// the extra motion is a wander instead of a diagonal line.
static const int16_t WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX[WEATHER_LIGHT_SNOW_FLAKE_FALL_STEP_COUNT] = {
  -1, 1, 0,
};

// Mirrors weather_light_rain_drop_state, plus a sway_px out-param read
// straight from WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX at the same row-local step
// used for percent -- 0 whenever the flake isn't actively falling (hidden
// or at rest), same as percent's own hidden/rest handling.
static void weather_light_snow_flake_state(
    int flake_index, bool *visible, int16_t *percent, int16_t *sway_px) {
  if (s_weather_light_snow_anim_step < 0) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  int local_step = s_weather_light_snow_anim_step -
      (WEATHER_LIGHT_SNOW_FLAKE_IS_ROW_B[flake_index] ? WEATHER_LIGHT_SNOW_ROW_B_DELAY : 0);
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    *sway_px = 0;
    return;
  }
  if (local_step > WEATHER_LIGHT_SNOW_FLAKE_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  *visible = true;
  *percent = WEATHER_LIGHT_SNOW_FLAKE_FALL_PERCENT[local_step - 1];
  *sway_px = WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX[local_step - 1];
}

// weather-heavy-snow.pdc's 3 flakes, same "+" cross/two-command-per-flake
// shape as WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX, now command indices 0-5
// after the same byte-level reorder (see
// resources/images/THIRD_PARTY_NOTICES.md); the cloud outline moved to
// index 6 and its detail line to index 7. Geometry decoded directly from
// the .pdc's own point data, same convention as WEATHER_LIGHT_SNOW_FLAKE_
// LINES (each line's two points stored in gdraw_command_set_point's own
// point order, not an inner/outer convention). Flake 0 is left (upper,
// centered (5,17)), flake 1 is middle (lower, centered (11,22)), flake 2
// is right (upper, centered (16,17)) -- the icon's own layout.
#define WEATHER_HEAVY_SNOW_FLAKE_COUNT 3
static const uint8_t WEATHER_HEAVY_SNOW_FLAKE_COMMAND_IDX[WEATHER_HEAVY_SNOW_FLAKE_COUNT][2] = {
  {0, 1},
  {2, 3},
  {4, 5},
};
static const LinePoints WEATHER_HEAVY_SNOW_FLAKE_LINES[WEATHER_HEAVY_SNOW_FLAKE_COUNT][2] = {
  { // flake 0, left, centered (5,17)
    { {5, 19}, {5, 15} },
    { {3, 17}, {7, 17} },
  },
  { // flake 1, middle, centered (11,22)
    { {11, 24}, {11, 20} },
    { {9, 22}, {13, 22} },
  },
  { // flake 2, right, centered (16,17)
    { {16, 19}, {16, 15} },
    { {14, 17}, {18, 17} },
  },
};
// Per-flake row delay for the left-to-right cascade -- flake 0 (left) is
// row A (delay 0), flake 1 (middle) is row B (WEATHER_HEAVY_SNOW_ROW_B_
// DELAY), flake 2 (right) is row C (WEATHER_HEAVY_SNOW_ROW_C_DELAY).
static const int16_t WEATHER_HEAVY_SNOW_FLAKE_DELAY[WEATHER_HEAVY_SNOW_FLAKE_COUNT] = {
  0,
  WEATHER_HEAVY_SNOW_ROW_B_DELAY,
  WEATHER_HEAVY_SNOW_ROW_C_DELAY,
};

// Mirrors weather_light_snow_flake_state, but reads the per-flake delay
// from WEATHER_HEAVY_SNOW_FLAKE_DELAY directly instead of a boolean row
// switch, since there are 3 waves here rather than 2.
static void weather_heavy_snow_flake_state(
    int flake_index, bool *visible, int16_t *percent, int16_t *sway_px) {
  if (s_weather_heavy_snow_anim_step < 0) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  int local_step = s_weather_heavy_snow_anim_step - WEATHER_HEAVY_SNOW_FLAKE_DELAY[flake_index];
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    *sway_px = 0;
    return;
  }
  if (local_step > WEATHER_LIGHT_SNOW_FLAKE_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  *visible = true;
  *percent = WEATHER_LIGHT_SNOW_FLAKE_FALL_PERCENT[local_step - 1];
  *sway_px = WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX[local_step - 1];
}

// weather-cloudy.pdc's two cloud lobes -- command 0 is the front (larger,
// lower-left) lobe's outline (14 points, closed -- one consecutive
// duplicate point at (6,17), preserved exactly rather than deduped, since
// it's harmless and keeping the array a direct transcription of the .pdc's
// own point data is what keeps rest geometry trustworthy) with command 3
// its detail line; command 1 is the back (smaller, upper-right) lobe's
// outline (13 points, closed) with command 2 its detail line. Decoded
// directly from the .pdc's own point data, same convention as every other
// weather icon's geometry table. Front lobe spans y13-24, back lobe spans
// y1-10 -- the same 3px gap convention as the rain/snow icons' cloud-to-
// falling-element gap, just between the two lobes themselves here.
#define WEATHER_CLOUDY_FRONT_OUTLINE_COMMAND_IDX 0
#define WEATHER_CLOUDY_FRONT_OUTLINE_COUNT 14
#define WEATHER_CLOUDY_FRONT_DETAIL_COMMAND_IDX 3
#define WEATHER_CLOUDY_BACK_OUTLINE_COMMAND_IDX 1
#define WEATHER_CLOUDY_BACK_OUTLINE_COUNT 13
#define WEATHER_CLOUDY_BACK_DETAIL_COMMAND_IDX 2
static const GPoint WEATHER_CLOUDY_FRONT_OUTLINE[WEATHER_CLOUDY_FRONT_OUTLINE_COUNT] = {
  {22, 24}, {24, 22}, {24, 19}, {21, 16}, {17, 16}, {14, 13}, {10, 13},
  {6, 17}, {6, 17}, {3, 17}, {1, 19}, {1, 22}, {3, 24}, {22, 24},
};
static const GPoint WEATHER_CLOUDY_FRONT_DETAIL[2] = {
  {6, 17}, {8, 19},
};
static const GPoint WEATHER_CLOUDY_BACK_OUTLINE[WEATHER_CLOUDY_BACK_OUTLINE_COUNT] = {
  {9, 10}, {7, 8}, {7, 5}, {9, 3}, {13, 3}, {15, 1}, {18, 1},
  {20, 3}, {22, 3}, {24, 5}, {24, 8}, {22, 10}, {9, 10},
};
static const GPoint WEATHER_CLOUDY_BACK_DETAIL[2] = {
  {20, 3}, {18, 5},
};

// Derives one lobe's hidden/visible state and drift-progress percent (0 =
// still at its starting offset corner, 100 = at rest) from the single
// shared s_weather_cloudy_anim_step counter -- mirrors
// weather_light_rain_drop_state exactly, just with the front lobe delayed
// behind the back lobe instead of a row-B boolean.
static void weather_cloudy_lobe_state(bool is_front, bool *visible, int16_t *percent) {
  if (s_weather_cloudy_anim_step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = s_weather_cloudy_anim_step - (is_front ? WEATHER_CLOUDY_LOBE_B_DELAY : 0);
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    return;
  }
  if (local_step > WEATHER_LIGHT_RAIN_DROP_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    return;
  }
  *visible = true;
  *percent = WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT[local_step - 1];
}

// Moves one lobe's outline + detail line together as a rigid group, diagonally
// in from offset_sign's corner toward rest (offset_sign +1 = back lobe,
// starts up-and-right; -1 = front lobe, starts down-and-left -- see
// WEATHER_CLOUDY_LOBE_DRIFT_OFFSET_PX). Unlike the rain/snow icons' open-
// stroke falling elements, these are filled closed shapes, so hiding one
// needs both fill and stroke cleared, not just stroke -- and the fill/
// stroke colors used when visible have to match retint_icons' own choice
// (background for a closed shape's fill, text for stroke), not
// s_color_text for both, or the lobe would render as a solid blob instead
// of an outlined cloud.
static void weather_cloudy_draw_lobe(GDrawCommand *outline, GDrawCommand *detail,
                                      const GPoint *rest_outline, int outline_count,
                                      const GPoint *rest_detail,
                                      bool visible, int16_t percent, int16_t offset_sign) {
  if (outline) {
    gdraw_command_set_fill_color(outline, visible ? s_color_background : GColorClear);
    gdraw_command_set_stroke_color(outline, visible ? s_color_text : GColorClear);
  }
  if (detail) {
    gdraw_command_set_stroke_color(detail, visible ? s_color_text : GColorClear);
  }
  if (!visible) return;
  int16_t shift = (int16_t)(WEATHER_CLOUDY_LOBE_DRIFT_OFFSET_PX * (100 - percent) / 100);
  int16_t shift_x = (int16_t)(offset_sign * shift);
  int16_t shift_y = (int16_t)(-offset_sign * shift);
  if (outline) {
    for (int i = 0; i < outline_count; i++) {
      GPoint p = rest_outline[i];
      GPoint shifted = {
        .x = weather_precise_coord((int16_t)(p.x + shift_x)),
        .y = weather_precise_coord((int16_t)(p.y + shift_y)),
      };
      gdraw_command_set_point(outline, i, shifted);
    }
  }
  if (detail) {
    for (int i = 0; i < 2; i++) {
      GPoint p = rest_detail[i];
      GPoint shifted = {
        .x = weather_precise_coord((int16_t)(p.x + shift_x)),
        .y = weather_precise_coord((int16_t)(p.y + shift_y)),
      };
      gdraw_command_set_point(detail, i, shifted);
    }
  }
}

// weather-generic.pdc's 2 rays, post-reorder command indices 1 (top,
// pointing straight up) and 2 (upper-left diagonal) -- unaffected by the
// mark/cloud reorder below since only the marks and cloud moved. Same
// inner/outer convention as WEATHER_SUNNY_RAYS/WEATHER_PARTLY_CLOUDY_RAYS:
// only the outer (far-from-sun) point ever moves, decoded directly from
// the .pdc's own point data. Both rays happen to store outer at point
// index 0, confirmed rather than assumed (see WEATHER_SUNNY_RAY_OUTER_IDX
// for why that's checked per-ray, not taken for granted).
#define WEATHER_GENERIC_RAY_COUNT 2
static const uint8_t WEATHER_GENERIC_RAY_COMMAND_IDX[WEATHER_GENERIC_RAY_COUNT] = {
  1, 2,
};
static const RayPoints WEATHER_GENERIC_RAYS[WEATHER_GENERIC_RAY_COUNT] = {
  { {20, 3}, {20, 1} },
  { {15, 5}, {13, 3} },
};
static const uint8_t WEATHER_GENERIC_RAY_OUTER_IDX[WEATHER_GENERIC_RAY_COUNT] = {
  0, 0,
};

// Percent grown for each step of the shared s_weather_generic_anim_step
// counter -- the first 5 entries are WEATHER_RAY_GROW_PERCENT verbatim
// (sunny's own bounce), the remaining entries hold at 100 (rest) while the
// marks' longer cascade (see WEATHER_GENERIC_MARK_DELAY below) keeps
// running -- same "pad the shorter table with rest" approach as any other
// shared-counter animation, sized to WEATHER_GENERIC_ANIM_STEP_COUNT.
static const int16_t WEATHER_GENERIC_RAY_PERCENT[WEATHER_GENERIC_ANIM_STEP_COUNT] = {
  0, 70, 135, 85, 105, 100, 100, 100, 100,
};

static int16_t weather_generic_ray_percent(void) {
  if (s_weather_generic_anim_step < 0 ||
      s_weather_generic_anim_step >= WEATHER_GENERIC_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_GENERIC_RAY_PERCENT[s_weather_generic_anim_step];
}

// weather-generic.pdc's 3 drizzle marks -- post-reorder command indices 3
// (left), 4 (middle), 5 (right), each just a single 2-point open line
// (unlike light-snow/heavy-snow's 2-command "+" crosses), decoded directly
// from the .pdc's own point data. Reuses LinePoints (a plain p0/p1 pair,
// same as the snow flakes) rather than RayPoints, since these translate
// rigidly rather than growing from an anchor.
#define WEATHER_GENERIC_MARK_COUNT 3
static const uint8_t WEATHER_GENERIC_MARK_COMMAND_IDX[WEATHER_GENERIC_MARK_COUNT] = {
  3, 4, 5,
};
static const LinePoints WEATHER_GENERIC_MARKS[WEATHER_GENERIC_MARK_COUNT] = {
  { {4, 24}, {4, 23} },
  { {8, 24}, {8, 23} },
  { {12, 24}, {12, 23} },
};
// Per-mark delay for the left-to-right cascade -- reuses heavy-snow's own
// 3-wave row delays directly (same left/mid/right layout, same convention
// as this icon's ray table reusing sunny's).
static const int16_t WEATHER_GENERIC_MARK_DELAY[WEATHER_GENERIC_MARK_COUNT] = {
  0,
  WEATHER_HEAVY_SNOW_ROW_B_DELAY,
  WEATHER_HEAVY_SNOW_ROW_C_DELAY,
};

// Mirrors weather_cloudy_lobe_state exactly (same shared-counter-minus-
// delay derivation, same fall-in table), just reading each mark's delay
// from WEATHER_GENERIC_MARK_DELAY's 3-wave lookup instead of a boolean
// front/back split.
static void weather_generic_mark_state(int mark_index, bool *visible, int16_t *percent) {
  if (s_weather_generic_anim_step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = s_weather_generic_anim_step - WEATHER_GENERIC_MARK_DELAY[mark_index];
  if (local_step <= 0) {
    *visible = false;
    *percent = 0;
    return;
  }
  if (local_step > WEATHER_LIGHT_RAIN_DROP_FALL_STEP_COUNT) {
    *visible = true;
    *percent = 100;
    return;
  }
  *visible = true;
  *percent = WEATHER_LIGHT_RAIN_DROP_FALL_PERCENT[local_step - 1];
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
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_SUNNY]) {
      // Unconditional every draw (not just while s_weather_ray_grow_step is
      // mid-grow) for the same reason the heart's pulse-stroke toggle above
      // is unconditional -- it's what guarantees every ray is back at its
      // real resting length the instant the animation ends or gets reset
      // (e.g. animationsEnabled switched off mid-grow), rather than only on
      // whichever draw happened to be in flight when the step reset to -1.
      int16_t percent = weather_ray_grow_percent();
      GDrawCommandList *ray_list = gdraw_command_image_get_command_list(icon.pdc);
      for (int i = 0; i < WEATHER_SUNNY_RAY_COUNT; i++) {
        GDrawCommand *ray = gdraw_command_list_get_command(
            ray_list, WEATHER_SUNNY_RAY_FIRST_COMMAND_INDEX + i);
        if (!ray) continue;
        GPoint inner = WEATHER_SUNNY_RAYS[i].inner;
        GPoint outer = WEATHER_SUNNY_RAYS[i].outer;
        GPoint grown = {
          .x = weather_precise_coord(
              (int16_t)(inner.x + (outer.x - inner.x) * percent / 100)),
          .y = weather_precise_coord(
              (int16_t)(inner.y + (outer.y - inner.y) * percent / 100)),
        };
        gdraw_command_set_point(ray, WEATHER_SUNNY_RAY_OUTER_IDX[i], grown);
      }
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_PARTLY_CLOUDY]) {
      // Unconditional every draw for the same reason sunny's ray block
      // above is unconditional -- guarantees rays and cloud are both back
      // at rest the instant the animation ends or gets reset, rather than
      // only on whichever draw happened to be in flight when the step
      // reset to -1.
      int16_t ray_percent = weather_partly_cloudy_ray_percent();
      int16_t cloud_percent = weather_partly_cloudy_cloud_percent();
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);

      for (int i = 0; i < WEATHER_PARTLY_CLOUDY_RAY_COUNT; i++) {
        GDrawCommand *ray = gdraw_command_list_get_command(
            list, WEATHER_PARTLY_CLOUDY_RAY_COMMAND_IDX[i]);
        if (!ray) continue;
        GPoint inner = WEATHER_PARTLY_CLOUDY_RAYS[i].inner;
        GPoint outer = WEATHER_PARTLY_CLOUDY_RAYS[i].outer;
        GPoint grown = {
          .x = weather_precise_coord(
              (int16_t)(inner.x + (outer.x - inner.x) * ray_percent / 100)),
          .y = weather_precise_coord(
              (int16_t)(inner.y + (outer.y - inner.y) * ray_percent / 100)),
        };
        gdraw_command_set_point(ray, WEATHER_PARTLY_CLOUDY_RAY_OUTER_IDX[i], grown);
      }

      weather_partly_cloudy_scale_command(
          gdraw_command_list_get_command(list, WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE_COMMAND_IDX),
          WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE, WEATHER_PARTLY_CLOUDY_CLOUD_OUTLINE_COUNT,
          cloud_percent);
      weather_partly_cloudy_scale_command(
          gdraw_command_list_get_command(list, WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL_COMMAND_IDX),
          WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL, WEATHER_PARTLY_CLOUDY_CLOUD_DETAIL_COUNT,
          cloud_percent);
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_LIGHT_RAIN]) {
      // Unconditional every draw for the same reason as every other
      // weather icon's animation block above -- guarantees every drop is
      // back at rest (visible, resting position) the instant the
      // animation ends or gets reset, and guarantees the stroke color
      // toggle below survives a theme change (retint_icons resets every
      // command's stroke unconditionally -- see the heart pulse-stroke
      // comment in this function for why that toggle has to be reasserted
      // on every draw rather than only when the animation starts/stops).
      // Both points of each drop move together (a rigid translate, not a
      // length change) -- unlike sunny/partly-cloudy's rays, where only
      // the outer point ever moves and the inner point anchors the ray to
      // the disc/cloud.
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      for (int i = 0; i < WEATHER_LIGHT_RAIN_DROP_COUNT; i++) {
        GDrawCommand *drop = gdraw_command_list_get_command(
            list, WEATHER_LIGHT_RAIN_DROP_COMMAND_IDX[i]);
        if (!drop) continue;
        bool visible;
        int16_t percent;
        weather_light_rain_drop_state(i, &visible, &percent);
        gdraw_command_set_stroke_color(drop, visible ? s_color_text : GColorClear);
        if (!visible) continue;
        int16_t shift_y = -(int16_t)(WEATHER_LIGHT_RAIN_DROP_FALL_OFFSET_PX * (100 - percent) / 100);
        GPoint inner = WEATHER_LIGHT_RAIN_DROPS[i].inner;
        GPoint outer = WEATHER_LIGHT_RAIN_DROPS[i].outer;
        GPoint shifted_inner = {
          .x = weather_precise_coord(inner.x),
          .y = weather_precise_coord((int16_t)(inner.y + shift_y)),
        };
        GPoint shifted_outer = {
          .x = weather_precise_coord(outer.x),
          .y = weather_precise_coord((int16_t)(outer.y + shift_y)),
        };
        gdraw_command_set_point(drop, /*inner point index=*/1, shifted_inner);
        gdraw_command_set_point(drop, /*outer point index=*/0, shifted_outer);
      }
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_HEAVY_RAIN]) {
      // Mirrors the light-rain block above exactly (same unconditional-
      // every-draw reasoning, same rigid translate of both points, same
      // point-index convention), with one addition: each streak leans at a
      // 1:4 (x:y) slope, so the shift moves along X as well as Y in that
      // same ratio -- sliding down the streak's own line instead of
      // straight down across it (see
      // WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_X).
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      for (int i = 0; i < WEATHER_HEAVY_RAIN_STREAK_COUNT; i++) {
        GDrawCommand *streak = gdraw_command_list_get_command(
            list, WEATHER_HEAVY_RAIN_STREAK_COMMAND_IDX[i]);
        if (!streak) continue;
        bool visible;
        int16_t percent;
        weather_heavy_rain_streak_state(i, &visible, &percent);
        gdraw_command_set_stroke_color(streak, visible ? s_color_text : GColorClear);
        if (!visible) continue;
        int16_t shift_y = -(int16_t)(WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_Y * (100 - percent) / 100);
        int16_t shift_x = (int16_t)(WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_X * (100 - percent) / 100);
        GPoint inner = WEATHER_HEAVY_RAIN_STREAKS[i].inner;
        GPoint outer = WEATHER_HEAVY_RAIN_STREAKS[i].outer;
        GPoint shifted_inner = {
          .x = weather_precise_coord((int16_t)(inner.x + shift_x)),
          .y = weather_precise_coord((int16_t)(inner.y + shift_y)),
        };
        GPoint shifted_outer = {
          .x = weather_precise_coord((int16_t)(outer.x + shift_x)),
          .y = weather_precise_coord((int16_t)(outer.y + shift_y)),
        };
        gdraw_command_set_point(streak, /*inner point index=*/1, shifted_inner);
        gdraw_command_set_point(streak, /*outer point index=*/0, shifted_outer);
      }
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_LIGHT_SNOW]) {
      // Mirrors the light-rain/heavy-rain blocks above (same unconditional-
      // every-draw reasoning, same stroke-color hide trick, same rigid
      // translate), with two differences: each flake is TWO commands (a
      // "+" cross's vertical and horizontal strokes, see
      // WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX) that must move together as
      // one rigid unit, and the vertical ease is paired with a small
      // horizontal sway (see WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX) so the
      // flake wanders down instead of dropping in a straight line.
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      for (int i = 0; i < WEATHER_LIGHT_SNOW_FLAKE_COUNT; i++) {
        bool visible;
        int16_t percent;
        int16_t sway_px;
        weather_light_snow_flake_state(i, &visible, &percent, &sway_px);
        int16_t shift_y =
            -(int16_t)(WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX * (100 - percent) / 100);
        for (int line = 0; line < 2; line++) {
          GDrawCommand *cmd = gdraw_command_list_get_command(
              list, WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX[i][line]);
          if (!cmd) continue;
          gdraw_command_set_stroke_color(cmd, visible ? s_color_text : GColorClear);
          if (!visible) continue;
          GPoint p0 = WEATHER_LIGHT_SNOW_FLAKE_LINES[i][line].p0;
          GPoint p1 = WEATHER_LIGHT_SNOW_FLAKE_LINES[i][line].p1;
          GPoint shifted_p0 = {
            .x = weather_precise_coord((int16_t)(p0.x + sway_px)),
            .y = weather_precise_coord((int16_t)(p0.y + shift_y)),
          };
          GPoint shifted_p1 = {
            .x = weather_precise_coord((int16_t)(p1.x + sway_px)),
            .y = weather_precise_coord((int16_t)(p1.y + shift_y)),
          };
          gdraw_command_set_point(cmd, 0, shifted_p0);
          gdraw_command_set_point(cmd, 1, shifted_p1);
        }
      }
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_HEAVY_SNOW]) {
      // Mirrors the light-snow block above exactly (same two-command-per-
      // flake rigid unit, same vertical ease + sway), just driven by
      // weather_heavy_snow_flake_state's 3-wave delay lookup instead of
      // light-snow's 2-row boolean split.
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      for (int i = 0; i < WEATHER_HEAVY_SNOW_FLAKE_COUNT; i++) {
        bool visible;
        int16_t percent;
        int16_t sway_px;
        weather_heavy_snow_flake_state(i, &visible, &percent, &sway_px);
        int16_t shift_y =
            -(int16_t)(WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX * (100 - percent) / 100);
        for (int line = 0; line < 2; line++) {
          GDrawCommand *cmd = gdraw_command_list_get_command(
              list, WEATHER_HEAVY_SNOW_FLAKE_COMMAND_IDX[i][line]);
          if (!cmd) continue;
          gdraw_command_set_stroke_color(cmd, visible ? s_color_text : GColorClear);
          if (!visible) continue;
          GPoint p0 = WEATHER_HEAVY_SNOW_FLAKE_LINES[i][line].p0;
          GPoint p1 = WEATHER_HEAVY_SNOW_FLAKE_LINES[i][line].p1;
          GPoint shifted_p0 = {
            .x = weather_precise_coord((int16_t)(p0.x + sway_px)),
            .y = weather_precise_coord((int16_t)(p0.y + shift_y)),
          };
          GPoint shifted_p1 = {
            .x = weather_precise_coord((int16_t)(p1.x + sway_px)),
            .y = weather_precise_coord((int16_t)(p1.y + shift_y)),
          };
          gdraw_command_set_point(cmd, 0, shifted_p0);
          gdraw_command_set_point(cmd, 1, shifted_p1);
        }
      }
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_CLOUDY]) {
      // Unlike every other weather icon's animation block above, there's no
      // falling element here -- both lobes *are* the whole icon, and each
      // is a rigid outline+detail group rather than a single line, so the
      // per-lobe work is delegated to weather_cloudy_draw_lobe rather than
      // inlined the way the rain/snow blocks above are.
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      bool back_visible, front_visible;
      int16_t back_percent, front_percent;
      weather_cloudy_lobe_state(/*is_front=*/false, &back_visible, &back_percent);
      weather_cloudy_lobe_state(/*is_front=*/true, &front_visible, &front_percent);
      weather_cloudy_draw_lobe(
          gdraw_command_list_get_command(list, WEATHER_CLOUDY_BACK_OUTLINE_COMMAND_IDX),
          gdraw_command_list_get_command(list, WEATHER_CLOUDY_BACK_DETAIL_COMMAND_IDX),
          WEATHER_CLOUDY_BACK_OUTLINE, WEATHER_CLOUDY_BACK_OUTLINE_COUNT,
          WEATHER_CLOUDY_BACK_DETAIL, back_visible, back_percent, /*offset_sign=*/1);
      weather_cloudy_draw_lobe(
          gdraw_command_list_get_command(list, WEATHER_CLOUDY_FRONT_OUTLINE_COMMAND_IDX),
          gdraw_command_list_get_command(list, WEATHER_CLOUDY_FRONT_DETAIL_COMMAND_IDX),
          WEATHER_CLOUDY_FRONT_OUTLINE, WEATHER_CLOUDY_FRONT_OUTLINE_COUNT,
          WEATHER_CLOUDY_FRONT_DETAIL, front_visible, front_percent, /*offset_sign=*/-1);
    } else if (icon.pdc == s_weather_icon_images[WEATHER_ICON_INDEX_GENERIC]) {
      // Combines sunny's ray-bounce block above and the rain/snow fall-in
      // blocks above, both driven off the single shared
      // s_weather_generic_anim_step counter -- same "one shared step,
      // multiple tables" convention as partly-cloudy's rays+cloud block.
      // Unconditional every draw, same reasoning as every other animated
      // weather icon's block above.
      GDrawCommandList *list = gdraw_command_image_get_command_list(icon.pdc);
      int16_t ray_percent = weather_generic_ray_percent();
      for (int i = 0; i < WEATHER_GENERIC_RAY_COUNT; i++) {
        GDrawCommand *ray = gdraw_command_list_get_command(
            list, WEATHER_GENERIC_RAY_COMMAND_IDX[i]);
        if (!ray) continue;
        GPoint inner = WEATHER_GENERIC_RAYS[i].inner;
        GPoint outer = WEATHER_GENERIC_RAYS[i].outer;
        GPoint grown = {
          .x = weather_precise_coord(
              (int16_t)(inner.x + (outer.x - inner.x) * ray_percent / 100)),
          .y = weather_precise_coord(
              (int16_t)(inner.y + (outer.y - inner.y) * ray_percent / 100)),
        };
        gdraw_command_set_point(ray, WEATHER_GENERIC_RAY_OUTER_IDX[i], grown);
      }
      for (int i = 0; i < WEATHER_GENERIC_MARK_COUNT; i++) {
        GDrawCommand *mark = gdraw_command_list_get_command(
            list, WEATHER_GENERIC_MARK_COMMAND_IDX[i]);
        if (!mark) continue;
        bool visible;
        int16_t percent;
        weather_generic_mark_state(i, &visible, &percent);
        gdraw_command_set_stroke_color(mark, visible ? s_color_text : GColorClear);
        if (!visible) continue;
        int16_t shift_y =
            -(int16_t)(WEATHER_LIGHT_RAIN_DROP_FALL_OFFSET_PX * (100 - percent) / 100);
        GPoint p0 = WEATHER_GENERIC_MARKS[i].p0;
        GPoint p1 = WEATHER_GENERIC_MARKS[i].p1;
        GPoint shifted_p0 = {
          .x = weather_precise_coord(p0.x),
          .y = weather_precise_coord((int16_t)(p0.y + shift_y)),
        };
        GPoint shifted_p1 = {
          .x = weather_precise_coord(p1.x),
          .y = weather_precise_coord((int16_t)(p1.y + shift_y)),
        };
        gdraw_command_set_point(mark, 0, shifted_p0);
        gdraw_command_set_point(mark, 1, shifted_p1);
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

// Narrow badge: icon above a text value, centered at the screen's true
// vertical center — where the inscribed circle is at its widest. Shared by
// every slot type except SLOT_DATE (see draw_narrow_date_badge).
static void draw_narrow_badge(GContext *ctx, GRect bounds, SafeArea area,
                               bool on_right, Icon icon, int16_t icon_size,
                               const char *text) {
  int16_t column_center_x = narrow_badge_column_center_x(on_right);

  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);

  int16_t content_height = icon_size + NARROW_BADGE_ICON_GAP + text_size.h;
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
}

// SLOT_DATE's narrow-badge rendering: no icon, so instead of icon-above-text
// it's two centered text lines -- month abbreviation above day number (per
// draw_wide_date_row's single-line "JUL 30", split across two rows here
// since a narrow badge doesn't have the horizontal room for one line).
static void draw_narrow_date_badge(GContext *ctx, GRect bounds, SafeArea area,
                                    bool on_right) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char month_buf[8];
  static char day_buf[8];
  snprintf(month_buf, sizeof(month_buf), "%s", MONTH_ABBR[t->tm_mon]);
  snprintf(day_buf, sizeof(day_buf), "%02d", t->tm_mday);

  int16_t column_center_x = narrow_badge_column_center_x(on_right);

  GSize month_size = graphics_text_layout_get_content_size(
      month_buf, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);
  GSize day_size = graphics_text_layout_get_content_size(
      day_buf, s_badge_font, GRect(0, 0, bounds.size.w, 30),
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

static void format_weather_text(char *buf, size_t len) {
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
  if (s_weather_temp == NO_TEMP_READING) {
    snprintf(buf, len, "..");
  } else {
    snprintf(buf, len, "%d", (int)s_weather_temp);
  }
}

// Resolves a SlotType to its current icon/size/value text. Only handles the
// slot types that render as icon+text (Heart/Steps/Battery/Weather) --
// SLOT_NONE and SLOT_DATE are handled by their callers before reaching here
// (see draw_narrow_slot/draw_wide_slot), so they fall through to the same
// NULL-icon default as any unhandled value.
static void get_slot_content(SlotType type, Icon *icon_out, int16_t *icon_size_out,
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
      format_weather_text(text_out, text_len);
      icon_out->pdc = s_weather_icon_images[s_weather_icon_index];
      *icon_size_out = WEATHER_ICON_SIZE;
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
  get_slot_content(type, &icon, &icon_size, text, sizeof(text));
  draw_narrow_badge(ctx, bounds, area, on_right, icon, icon_size, text);
}

// Wide (icon left, value right, centered as one unit) row shared by the top
// and bottom slots. Uses s_badge_font, PixelRound.ttf at pixelHeight 14 —
// this font's 7-row grid fills its entire 490-unit em (unitsPerEm == 7 *
// cell size), so pixelHeight equals actual rendered height exactly, unlike
// the old VisitorTT1-based font. 14 == 2*7, landing each grid cell on an
// exact 2-physical-pixel square, and is also one of this font's clean sizes
// with no FreeType mono-hinting advance-width bug (see CLAUDE.md) — no
// trackingAdjust needed.
static void draw_wide_row(GContext *ctx, GRect bounds, SafeArea area, RowPosition position,
                           Icon icon, int16_t icon_size, const char *text) {
  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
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
  get_slot_content(type, &icon, &icon_size, text, sizeof(text));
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

// Cancels every weather-icon animation timer, regardless of which one (if
// any) is currently running, and resets every step back to -1 (at rest).
// Shared by main_window_unload, the animationsEnabled-off path in
// inbox_received_callback, and every start_weather_*_animation() function
// below -- each of the latter calls this before starting its own timer, so
// that changing weather icons mid-animation can't leave a previous icon's
// animation running (and forcing pointless redraws) after a new icon has
// already taken its place; only one weather-icon transition should ever be
// animating at a time, matching inbox_received_callback's own icon-changed
// dispatch, which only ever starts one of the 8 per incoming update.
static void cancel_all_weather_anim_timers(void) {
  if (s_weather_anim_timer) {
    app_timer_cancel(s_weather_anim_timer);
    s_weather_anim_timer = NULL;
  }
  s_weather_ray_grow_step = -1;
  if (s_weather_partly_cloudy_anim_timer) {
    app_timer_cancel(s_weather_partly_cloudy_anim_timer);
    s_weather_partly_cloudy_anim_timer = NULL;
  }
  s_weather_partly_cloudy_anim_step = -1;
  if (s_weather_light_rain_anim_timer) {
    app_timer_cancel(s_weather_light_rain_anim_timer);
    s_weather_light_rain_anim_timer = NULL;
  }
  s_weather_light_rain_anim_step = -1;
  if (s_weather_heavy_rain_anim_timer) {
    app_timer_cancel(s_weather_heavy_rain_anim_timer);
    s_weather_heavy_rain_anim_timer = NULL;
  }
  s_weather_heavy_rain_anim_step = -1;
  if (s_weather_light_snow_anim_timer) {
    app_timer_cancel(s_weather_light_snow_anim_timer);
    s_weather_light_snow_anim_timer = NULL;
  }
  s_weather_light_snow_anim_step = -1;
  if (s_weather_heavy_snow_anim_timer) {
    app_timer_cancel(s_weather_heavy_snow_anim_timer);
    s_weather_heavy_snow_anim_timer = NULL;
  }
  s_weather_heavy_snow_anim_step = -1;
  if (s_weather_cloudy_anim_timer) {
    app_timer_cancel(s_weather_cloudy_anim_timer);
    s_weather_cloudy_anim_timer = NULL;
  }
  s_weather_cloudy_anim_step = -1;
  if (s_weather_generic_anim_timer) {
    app_timer_cancel(s_weather_generic_anim_timer);
    s_weather_generic_anim_timer = NULL;
  }
  s_weather_generic_anim_step = -1;
}

static void weather_anim_timer_callback(void *context) {
  s_weather_anim_timer = NULL;
  if (s_weather_ray_grow_step >= 0) s_weather_ray_grow_step++;
  layer_mark_dirty(s_canvas_layer);
  bool grow_done = s_weather_ray_grow_step < 0 || s_weather_ray_grow_step >= WEATHER_RAY_GROW_STEP_COUNT;
  if (s_weather_ray_grow_step >= WEATHER_RAY_GROW_STEP_COUNT) s_weather_ray_grow_step = -1;
  if (!grow_done) {
    s_weather_anim_timer = app_timer_register(WEATHER_RAY_GROW_INTERVAL_MS, weather_anim_timer_callback, NULL);
  }
}

// Only sunny, partly-cloudy, and light-rain have dedicated animations so
// far -- see inbox_received_callback, which calls this only when the
// incoming icon index differs from the current one *and* the new one is
// WEATHER_ICON_INDEX_SUNNY. The remaining weather icon changes still swap
// instantly (issue #58's remaining icons).
static void start_weather_ray_grow_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_ray_grow_step = 0;
  s_weather_anim_timer = app_timer_register(WEATHER_RAY_GROW_INTERVAL_MS, weather_anim_timer_callback, NULL);
}

// Mirrors weather_anim_timer_callback/start_weather_ray_grow_animation
// above but for partly-cloudy's single shared step (see
// s_weather_partly_cloudy_anim_step) -- its own dedicated AppTimer rather
// than reusing sunny's, matching this repo's one-concern-one-timer
// convention (compare the separate heart-pulse and time-glitch timers).
static void weather_partly_cloudy_anim_timer_callback(void *context) {
  s_weather_partly_cloudy_anim_timer = NULL;
  if (s_weather_partly_cloudy_anim_step >= 0) s_weather_partly_cloudy_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_partly_cloudy_anim_step < 0 ||
      s_weather_partly_cloudy_anim_step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT;
  if (s_weather_partly_cloudy_anim_step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT) {
    s_weather_partly_cloudy_anim_step = -1;
  }
  if (!done) {
    s_weather_partly_cloudy_anim_timer = app_timer_register(
        WEATHER_PARTLY_CLOUDY_ANIM_INTERVAL_MS, weather_partly_cloudy_anim_timer_callback, NULL);
  }
}

static void start_weather_partly_cloudy_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_partly_cloudy_anim_step = 0;
  s_weather_partly_cloudy_anim_timer = app_timer_register(
      WEATHER_PARTLY_CLOUDY_ANIM_INTERVAL_MS, weather_partly_cloudy_anim_timer_callback, NULL);
}

// Mirrors weather_partly_cloudy_anim_timer_callback/
// start_weather_partly_cloudy_animation above -- its own dedicated
// AppTimer, same one-concern-one-timer convention -- despite driving two
// rows' worth of drops off the single shared step (see
// weather_light_rain_drop_state).
static void weather_light_rain_anim_timer_callback(void *context) {
  s_weather_light_rain_anim_timer = NULL;
  if (s_weather_light_rain_anim_step >= 0) s_weather_light_rain_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_light_rain_anim_step < 0 ||
      s_weather_light_rain_anim_step >= WEATHER_LIGHT_RAIN_ANIM_STEP_COUNT;
  if (s_weather_light_rain_anim_step >= WEATHER_LIGHT_RAIN_ANIM_STEP_COUNT) {
    s_weather_light_rain_anim_step = -1;
  }
  if (!done) {
    s_weather_light_rain_anim_timer = app_timer_register(
        WEATHER_LIGHT_RAIN_ANIM_INTERVAL_MS, weather_light_rain_anim_timer_callback, NULL);
  }
}

static void start_weather_light_rain_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_light_rain_anim_step = 0;
  s_weather_light_rain_anim_timer = app_timer_register(
      WEATHER_LIGHT_RAIN_ANIM_INTERVAL_MS, weather_light_rain_anim_timer_callback, NULL);
}

// Mirrors weather_light_rain_anim_timer_callback/
// start_weather_light_rain_animation above -- its own dedicated AppTimer,
// same one-concern-one-timer convention -- despite driving two rows' worth
// of streaks off the single shared step (see
// weather_heavy_rain_streak_state).
static void weather_heavy_rain_anim_timer_callback(void *context) {
  s_weather_heavy_rain_anim_timer = NULL;
  if (s_weather_heavy_rain_anim_step >= 0) s_weather_heavy_rain_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_heavy_rain_anim_step < 0 ||
      s_weather_heavy_rain_anim_step >= WEATHER_HEAVY_RAIN_ANIM_STEP_COUNT;
  if (s_weather_heavy_rain_anim_step >= WEATHER_HEAVY_RAIN_ANIM_STEP_COUNT) {
    s_weather_heavy_rain_anim_step = -1;
  }
  if (!done) {
    s_weather_heavy_rain_anim_timer = app_timer_register(
        WEATHER_HEAVY_RAIN_ANIM_INTERVAL_MS, weather_heavy_rain_anim_timer_callback, NULL);
  }
}

static void start_weather_heavy_rain_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_heavy_rain_anim_step = 0;
  s_weather_heavy_rain_anim_timer = app_timer_register(
      WEATHER_HEAVY_RAIN_ANIM_INTERVAL_MS, weather_heavy_rain_anim_timer_callback, NULL);
}

// Mirrors weather_light_rain_anim_timer_callback/
// start_weather_light_rain_animation above -- its own dedicated AppTimer,
// same one-concern-one-timer convention -- despite driving two rows' worth
// of flakes off the single shared step (see weather_light_snow_flake_state).
static void weather_light_snow_anim_timer_callback(void *context) {
  s_weather_light_snow_anim_timer = NULL;
  if (s_weather_light_snow_anim_step >= 0) s_weather_light_snow_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_light_snow_anim_step < 0 ||
      s_weather_light_snow_anim_step >= WEATHER_LIGHT_SNOW_ANIM_STEP_COUNT;
  if (s_weather_light_snow_anim_step >= WEATHER_LIGHT_SNOW_ANIM_STEP_COUNT) {
    s_weather_light_snow_anim_step = -1;
  }
  if (!done) {
    s_weather_light_snow_anim_timer = app_timer_register(
        WEATHER_LIGHT_SNOW_ANIM_INTERVAL_MS, weather_light_snow_anim_timer_callback, NULL);
  }
}

static void start_weather_light_snow_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_light_snow_anim_step = 0;
  s_weather_light_snow_anim_timer = app_timer_register(
      WEATHER_LIGHT_SNOW_ANIM_INTERVAL_MS, weather_light_snow_anim_timer_callback, NULL);
}

// Mirrors weather_light_snow_anim_timer_callback/
// start_weather_light_snow_animation above -- its own dedicated AppTimer,
// same one-concern-one-timer convention, despite driving three waves'
// worth of flakes off the single shared step (see
// weather_heavy_snow_flake_state).
static void weather_heavy_snow_anim_timer_callback(void *context) {
  s_weather_heavy_snow_anim_timer = NULL;
  if (s_weather_heavy_snow_anim_step >= 0) s_weather_heavy_snow_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_heavy_snow_anim_step < 0 ||
      s_weather_heavy_snow_anim_step >= WEATHER_HEAVY_SNOW_ANIM_STEP_COUNT;
  if (s_weather_heavy_snow_anim_step >= WEATHER_HEAVY_SNOW_ANIM_STEP_COUNT) {
    s_weather_heavy_snow_anim_step = -1;
  }
  if (!done) {
    s_weather_heavy_snow_anim_timer = app_timer_register(
        WEATHER_HEAVY_SNOW_ANIM_INTERVAL_MS, weather_heavy_snow_anim_timer_callback, NULL);
  }
}

static void start_weather_heavy_snow_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_heavy_snow_anim_step = 0;
  s_weather_heavy_snow_anim_timer = app_timer_register(
      WEATHER_HEAVY_SNOW_ANIM_INTERVAL_MS, weather_heavy_snow_anim_timer_callback, NULL);
}

// Mirrors weather_heavy_snow_anim_timer_callback/
// start_weather_heavy_snow_animation above -- its own dedicated AppTimer,
// same one-concern-one-timer convention, despite driving both lobes off the
// single shared step (see weather_cloudy_lobe_state).
static void weather_cloudy_anim_timer_callback(void *context) {
  s_weather_cloudy_anim_timer = NULL;
  if (s_weather_cloudy_anim_step >= 0) s_weather_cloudy_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_cloudy_anim_step < 0 ||
      s_weather_cloudy_anim_step >= WEATHER_CLOUDY_ANIM_STEP_COUNT;
  if (s_weather_cloudy_anim_step >= WEATHER_CLOUDY_ANIM_STEP_COUNT) {
    s_weather_cloudy_anim_step = -1;
  }
  if (!done) {
    s_weather_cloudy_anim_timer = app_timer_register(
        WEATHER_CLOUDY_ANIM_INTERVAL_MS, weather_cloudy_anim_timer_callback, NULL);
  }
}

static void start_weather_cloudy_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_cloudy_anim_step = 0;
  s_weather_cloudy_anim_timer = app_timer_register(
      WEATHER_CLOUDY_ANIM_INTERVAL_MS, weather_cloudy_anim_timer_callback, NULL);
}

// Mirrors weather_cloudy_anim_timer_callback/start_weather_cloudy_animation
// above -- its own dedicated AppTimer, same one-concern-one-timer
// convention, despite driving both the rays and the marks off the single
// shared step (see weather_generic_ray_percent/weather_generic_mark_state).
static void weather_generic_anim_timer_callback(void *context) {
  s_weather_generic_anim_timer = NULL;
  if (s_weather_generic_anim_step >= 0) s_weather_generic_anim_step++;
  layer_mark_dirty(s_canvas_layer);
  bool done = s_weather_generic_anim_step < 0 ||
      s_weather_generic_anim_step >= WEATHER_GENERIC_ANIM_STEP_COUNT;
  if (s_weather_generic_anim_step >= WEATHER_GENERIC_ANIM_STEP_COUNT) {
    s_weather_generic_anim_step = -1;
  }
  if (!done) {
    s_weather_generic_anim_timer = app_timer_register(
        WEATHER_GENERIC_ANIM_INTERVAL_MS, weather_generic_anim_timer_callback, NULL);
  }
}

static void start_weather_generic_animation() {
  if (!s_animations_enabled) return;
  cancel_all_weather_anim_timers();
  s_weather_generic_anim_step = 0;
  s_weather_generic_anim_timer = app_timer_register(
      WEATHER_GENERIC_ANIM_INTERVAL_MS, weather_generic_anim_timer_callback, NULL);
}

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
      if (s_time_anim_timer) {
        app_timer_cancel(s_time_anim_timer);
        s_time_anim_timer = NULL;
      }
      s_hours_glitch_step = -1;
      s_minutes_glitch_step = -1;
      if (s_heart_anim_timer) {
        app_timer_cancel(s_heart_anim_timer);
        s_heart_anim_timer = NULL;
      }
      s_heart_pulse_step = -1;
      cancel_all_weather_anim_timers();
    }
  }

  Tuple *temp_tuple = dict_find(iterator, MESSAGE_KEY_weatherTemp);
  if (temp_tuple) {
    s_weather_temp = temp_tuple->value->int32;
  }

  Tuple *icon_tuple = dict_find(iterator, MESSAGE_KEY_weatherIconIndex);
  if (icon_tuple) {
    int index = icon_tuple->value->int32;
    if (index >= 0 && index < WEATHER_ICON_COUNT) {
      // Only trigger an icon's own animation on a genuine change, not on
      // every redundant AppMessage sync that happens to resend the same
      // index (e.g. request_weather_update's 30-minute poll re-confirming
      // unchanged conditions) -- same reasoning as
      // update_heart_rate_data's own new_bpm != s_heart_rate_bpm check.
      bool icon_changed = index != s_weather_icon_index;
      if (icon_changed && index == WEATHER_ICON_INDEX_SUNNY) {
        start_weather_ray_grow_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_PARTLY_CLOUDY) {
        start_weather_partly_cloudy_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_LIGHT_RAIN) {
        start_weather_light_rain_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_HEAVY_RAIN) {
        start_weather_heavy_rain_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_LIGHT_SNOW) {
        start_weather_light_snow_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_HEAVY_SNOW) {
        start_weather_heavy_snow_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_CLOUDY) {
        start_weather_cloudy_animation();
      } else if (icon_changed && index == WEATHER_ICON_INDEX_GENERIC) {
        start_weather_generic_animation();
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
  Tuple *bg_tuple = dict_find(iterator, MESSAGE_KEY_colorBackground);
  if (bg_tuple) {
    s_color_background = GColorFromHEX(bg_tuple->value->int32);
    persist_write_int(PERSIST_KEY_COLOR_BACKGROUND, bg_tuple->value->int32);
    window_set_background_color(s_main_window, s_color_background);
  }

  Tuple *text_tuple = dict_find(iterator, MESSAGE_KEY_colorText);
  if (text_tuple) {
    s_color_text = GColorFromHEX(text_tuple->value->int32);
    persist_write_int(PERSIST_KEY_COLOR_TEXT, text_tuple->value->int32);
  }

  // Icon fills retint to background too (see retint_icons), so either color
  // changing needs a re-retint -- but Clay's Dark/Light preset picker sends
  // both colorBackground and colorText in the same settings save, and
  // retint_icons() re-walks every icon's command list (plus a per-pixel
  // loop over all 6 battery bitmaps), so retinting once here covers both
  // tuples instead of redoing that work twice for one settings save.
  if (bg_tuple || text_tuple) {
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

static void battery_handler(BatteryChargeState charge) {
  apply_battery_state(charge);
  layer_mark_dirty(s_canvas_layer);
}

// ============================================================================
// Health
// ============================================================================

static void update_steps_data() {
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricStepCount, start, end);
  if (mask & HealthServiceAccessibilityMaskAvailable) {
    s_steps_count = health_service_sum_today(HealthMetricStepCount);
  } else {
    s_steps_count = NO_STEPS_READING;
  }
}

// Mirrors time_anim_timer_callback's single-timer burst pattern (see
// TIME_ANIM_STEP_COUNT) but for one value instead of two independent rows.
static void heart_anim_timer_callback(void *context) {
  s_heart_anim_timer = NULL;
  if (s_heart_pulse_step >= 0) s_heart_pulse_step++;
  layer_mark_dirty(s_canvas_layer);
  bool pulse_done = s_heart_pulse_step < 0 || s_heart_pulse_step >= HEART_PULSE_STEP_COUNT;
  if (s_heart_pulse_step >= HEART_PULSE_STEP_COUNT) s_heart_pulse_step = -1;
  if (!pulse_done) {
    s_heart_anim_timer = app_timer_register(HEART_PULSE_INTERVAL_MS, heart_anim_timer_callback, NULL);
  }
}

static void start_heart_pulse_animation() {
  if (!s_animations_enabled) return;
  s_heart_pulse_step = 0;
  if (!s_heart_anim_timer) {
    s_heart_anim_timer = app_timer_register(HEART_PULSE_INTERVAL_MS, heart_anim_timer_callback, NULL);
  }
}

static void update_heart_rate_data() {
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
  if (s_heart_rate_initialized && new_bpm != s_heart_rate_bpm) {
    start_heart_pulse_animation();
  }
  s_heart_rate_bpm = new_bpm;
  s_heart_rate_initialized = true;
}

// Only refreshes the metric(s) the firing HealthEventType actually documents
// as having changed (see pebble.h's own doc comments on each value), rather
// than unconditionally re-querying both steps and heart rate on every health
// event regardless of type -- HealthEventSleepUpdate/HealthEventMetricAlert/
// HealthEventHRVUpdate cover metrics this face doesn't show at all (no sleep
// or HRV complication, and no health_service_register_metric_alert call), so
// there's nothing to refresh or redraw for them.
static void health_handler(HealthEventType event, void *context) {
  switch (event) {
    case HealthEventSignificantUpdate:
      // "All data is considered as outdated" -- e.g. right after subscribing,
      // or on a day rollover -- so refresh everything this face tracks.
      update_steps_data();
      update_heart_rate_data();
      break;
    case HealthEventMovementUpdate:
      update_steps_data();
      break;
    case HealthEventHeartRateUpdate:
      update_heart_rate_data();
      break;
    default:
      return;
  }
  layer_mark_dirty(s_canvas_layer);
}

// ============================================================================
// Time handling
// ============================================================================

// Advances whichever glitch step(s) are active and reschedules only while
// at least one row hasn't reached its settle frame yet -- stopping the
// timer outright once both are done avoids a free-running timer between
// ticks, matching this repo's convention of brief app_timer_register()
// bursts rather than continuous redraws (see CLAUDE.md). A row's step is
// reset to -1 the moment its settle frame (step == TIME_ANIM_STEP_COUNT)
// has been drawn, both to mark it done for this callback's own
// reschedule check and so the *next* tick's start_time_animation begins
// from a clean -1 rather than a stale finished value.
static void time_anim_timer_callback(void *context) {
  s_time_anim_timer = NULL;
  if (s_hours_glitch_step >= 0) s_hours_glitch_step++;
  if (s_minutes_glitch_step >= 0) s_minutes_glitch_step++;
  layer_mark_dirty(s_canvas_layer);
  bool hours_done = s_hours_glitch_step < 0 || s_hours_glitch_step >= TIME_ANIM_STEP_COUNT;
  bool minutes_done = s_minutes_glitch_step < 0 || s_minutes_glitch_step >= TIME_ANIM_STEP_COUNT;
  if (s_hours_glitch_step >= TIME_ANIM_STEP_COUNT) s_hours_glitch_step = -1;
  if (s_minutes_glitch_step >= TIME_ANIM_STEP_COUNT) s_minutes_glitch_step = -1;
  if (!hours_done || !minutes_done) {
    s_time_anim_timer = app_timer_register(TIME_ANIM_INTERVAL_MS, time_anim_timer_callback, NULL);
  }
}

// Kicks off the minute row's glitch on every tick (MINUTE_UNIT fires
// exactly once per minute change, so every tick_handler call is a real
// minute change) and the hour row's alongside it only when the hour also
// rolled over (tm_min == 0, the same signal request_weather_update already
// uses below). No-ops entirely when animations are turned off in Settings
// (see s_animations_enabled/inbox_received_callback) -- the steps then
// simply never leave -1, so draw_time always takes its plain, non-glitchy
// path.
static void start_time_animation(bool new_hour) {
  if (!s_animations_enabled) return;
  s_minutes_glitch_step = 0;
  if (new_hour) {
    s_hours_glitch_step = 0;
  }
  if (!s_time_anim_timer) {
    s_time_anim_timer = app_timer_register(TIME_ANIM_INTERVAL_MS, time_anim_timer_callback, NULL);
  }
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
  if (s_time_anim_timer) {
    app_timer_cancel(s_time_anim_timer);
    s_time_anim_timer = NULL;
  }
  if (s_heart_anim_timer) {
    app_timer_cancel(s_heart_anim_timer);
    s_heart_anim_timer = NULL;
  }
  cancel_all_weather_anim_timers();
  layer_destroy(s_canvas_layer);
  for (int i = 0; i < WEATHER_ICON_COUNT; i++) {
    gdraw_command_image_destroy(s_weather_icon_images[i]);
  }
  gdraw_command_image_destroy(s_steps_icon_image);
  gdraw_command_image_destroy(s_heart_icon_image);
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

  request_weather_update();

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

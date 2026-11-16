#include <pebble.h>

#include "weather_anim.h"

// Glitch's per-icon weather "data refresh" animations, moved out of main.c
// (issue #134). Everything here is pure pose math on an already-loaded
// GDrawCommandImage: the animation clock (s_weather_anim_step and its
// AppTimer) and the theme colors stay in main.c and are passed in, so this
// file holds no state of its own. Comments below that mention
// s_weather_anim_step, draw_icon_in_rect, or inbox_received_callback refer
// to main.c, where those still live.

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
// drives both tables (see s_weather_anim_step) rather than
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
// counter drives both (see s_weather_anim_step), same "one clock,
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

// Per-icon step count/interval for whichever weather-icon animation is
// currently running, indexed by WEATHER_ICON_INDEX_* -- see
// s_weather_anim_icon_index below and weather_anim_timer_callback, which
// looks up both tables to know when to stop and how long to wait for the
// next frame.
static const int16_t WEATHER_ANIM_STEP_COUNT[WEATHER_ICON_COUNT] = {
  WEATHER_RAY_GROW_STEP_COUNT,            // WEATHER_ICON_INDEX_SUNNY
  WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT,  // WEATHER_ICON_INDEX_PARTLY_CLOUDY
  WEATHER_CLOUDY_ANIM_STEP_COUNT,         // WEATHER_ICON_INDEX_CLOUDY
  WEATHER_GENERIC_ANIM_STEP_COUNT,        // WEATHER_ICON_INDEX_GENERIC
  WEATHER_LIGHT_RAIN_ANIM_STEP_COUNT,     // WEATHER_ICON_INDEX_LIGHT_RAIN
  WEATHER_HEAVY_RAIN_ANIM_STEP_COUNT,     // WEATHER_ICON_INDEX_HEAVY_RAIN
  WEATHER_LIGHT_SNOW_ANIM_STEP_COUNT,     // WEATHER_ICON_INDEX_LIGHT_SNOW
  WEATHER_HEAVY_SNOW_ANIM_STEP_COUNT,     // WEATHER_ICON_INDEX_HEAVY_SNOW
};
static const uint16_t WEATHER_ANIM_INTERVAL_MS[WEATHER_ICON_COUNT] = {
  WEATHER_RAY_GROW_INTERVAL_MS,
  WEATHER_PARTLY_CLOUDY_ANIM_INTERVAL_MS,
  WEATHER_CLOUDY_ANIM_INTERVAL_MS,
  WEATHER_GENERIC_ANIM_INTERVAL_MS,
  WEATHER_LIGHT_RAIN_ANIM_INTERVAL_MS,
  WEATHER_HEAVY_RAIN_ANIM_INTERVAL_MS,
  WEATHER_LIGHT_SNOW_ANIM_INTERVAL_MS,
  WEATHER_HEAVY_SNOW_ANIM_INTERVAL_MS,
};

int16_t weather_anim_step_count(int icon_index) {
  if (icon_index < 0 || icon_index >= WEATHER_ICON_COUNT) return 0;
  return WEATHER_ANIM_STEP_COUNT[icon_index];
}

uint16_t weather_anim_interval_ms(int icon_index) {
  if (icon_index < 0 || icon_index >= WEATHER_ICON_COUNT) return 0;
  return WEATHER_ANIM_INTERVAL_MS[icon_index];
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

static int16_t weather_ray_grow_percent(int step) {
  if (step < 0 || step >= WEATHER_RAY_GROW_STEP_COUNT) {
    return 100;
  }
  return WEATHER_RAY_GROW_PERCENT[step];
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
// steps -- see s_weather_anim_step. Rays start overextended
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

static int16_t weather_partly_cloudy_ray_percent(int step) {
  if (step < 0 ||
      step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_PARTLY_CLOUDY_RAY_PERCENT[step];
}

static int16_t weather_partly_cloudy_cloud_percent(int step) {
  if (step < 0 ||
      step >= WEATHER_PARTLY_CLOUDY_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_PARTLY_CLOUDY_CLOUD_PERCENT[step];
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
// single shared s_weather_anim_step counter -- row B's local
// step is just the shared step minus its delay, so both rows run the
// exact same hidden -> fall -> rest sequence, just offset in time. At rest
// (s_weather_anim_step == -1) every drop is simply visible at
// its resting position, same as every other weather icon's idle state.
static void weather_light_rain_drop_state(int step, int drop_index, bool *visible, int16_t *percent) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = step -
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
static void weather_heavy_rain_streak_state(int step, int streak_index, bool *visible, int16_t *percent) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = step -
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
    int step, int flake_index, bool *visible, int16_t *percent, int16_t *sway_px) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  int local_step = step -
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
    int step, int flake_index, bool *visible, int16_t *percent, int16_t *sway_px) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    *sway_px = 0;
    return;
  }
  int local_step = step - WEATHER_HEAVY_SNOW_FLAKE_DELAY[flake_index];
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
// shared s_weather_anim_step counter -- mirrors
// weather_light_rain_drop_state exactly, just with the front lobe delayed
// behind the back lobe instead of a row-B boolean.
static void weather_cloudy_lobe_state(int step, bool is_front, bool *visible, int16_t *percent) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = step - (is_front ? WEATHER_CLOUDY_LOBE_B_DELAY : 0);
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
                                      bool visible, int16_t percent, int16_t offset_sign,
                                      GColor ink, GColor background) {
  if (outline) {
    gdraw_command_set_fill_color(outline, visible ? background : GColorClear);
    gdraw_command_set_stroke_color(outline, visible ? ink : GColorClear);
  }
  if (detail) {
    gdraw_command_set_stroke_color(detail, visible ? ink : GColorClear);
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

// Percent grown for each step of the shared s_weather_anim_step
// counter -- the first 5 entries are WEATHER_RAY_GROW_PERCENT verbatim
// (sunny's own bounce), the remaining entries hold at 100 (rest) while the
// marks' longer cascade (see WEATHER_GENERIC_MARK_DELAY below) keeps
// running -- same "pad the shorter table with rest" approach as any other
// shared-counter animation, sized to WEATHER_GENERIC_ANIM_STEP_COUNT.
static const int16_t WEATHER_GENERIC_RAY_PERCENT[WEATHER_GENERIC_ANIM_STEP_COUNT] = {
  0, 70, 135, 85, 105, 100, 100, 100, 100,
};

static int16_t weather_generic_ray_percent(int step) {
  if (step < 0 ||
      step >= WEATHER_GENERIC_ANIM_STEP_COUNT) {
    return 100;
  }
  return WEATHER_GENERIC_RAY_PERCENT[step];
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
static void weather_generic_mark_state(int step, int mark_index, bool *visible, int16_t *percent) {
  if (step < 0) {
    *visible = true;
    *percent = 100;
    return;
  }
  int local_step = step - WEATHER_GENERIC_MARK_DELAY[mark_index];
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

// Unconditional on every draw, for every icon (not just mid-animation):
// writing the rest pose at step -1 is what guarantees an icon snaps back
// to its source-art geometry the instant an animation ends or is reset.
void weather_anim_apply_pose(GDrawCommandImage *image, int icon_index, int step,
                             GColor ink, GColor background) {
  if (!image) return;
  if (icon_index == WEATHER_ICON_INDEX_SUNNY) {
    // Unconditional every draw (not just while s_weather_anim_step is
    // mid-grow) for the same reason the heart's pulse-stroke toggle above
    // is unconditional -- it's what guarantees every ray is back at its
    // real resting length the instant the animation ends or gets reset
    // (e.g. animationsEnabled switched off mid-grow), rather than only on
    // whichever draw happened to be in flight when the step reset to -1.
    int16_t percent = weather_ray_grow_percent(step);
    GDrawCommandList *ray_list = gdraw_command_image_get_command_list(image);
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
  } else if (icon_index == WEATHER_ICON_INDEX_PARTLY_CLOUDY) {
    // Unconditional every draw for the same reason sunny's ray block
    // above is unconditional -- guarantees rays and cloud are both back
    // at rest the instant the animation ends or gets reset, rather than
    // only on whichever draw happened to be in flight when the step
    // reset to -1.
    int16_t ray_percent = weather_partly_cloudy_ray_percent(step);
    int16_t cloud_percent = weather_partly_cloudy_cloud_percent(step);
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);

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
  } else if (icon_index == WEATHER_ICON_INDEX_LIGHT_RAIN) {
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
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    for (int i = 0; i < WEATHER_LIGHT_RAIN_DROP_COUNT; i++) {
      GDrawCommand *drop = gdraw_command_list_get_command(
          list, WEATHER_LIGHT_RAIN_DROP_COMMAND_IDX[i]);
      if (!drop) continue;
      bool visible;
      int16_t percent;
      weather_light_rain_drop_state(step, i, &visible, &percent);
      gdraw_command_set_stroke_color(drop, visible ? ink : GColorClear);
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
  } else if (icon_index == WEATHER_ICON_INDEX_HEAVY_RAIN) {
    // Mirrors the light-rain block above exactly (same unconditional-
    // every-draw reasoning, same rigid translate of both points, same
    // point-index convention), with one addition: each streak leans at a
    // 1:4 (x:y) slope, so the shift moves along X as well as Y in that
    // same ratio -- sliding down the streak's own line instead of
    // straight down across it (see
    // WEATHER_HEAVY_RAIN_STREAK_FALL_OFFSET_PX_X).
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    for (int i = 0; i < WEATHER_HEAVY_RAIN_STREAK_COUNT; i++) {
      GDrawCommand *streak = gdraw_command_list_get_command(
          list, WEATHER_HEAVY_RAIN_STREAK_COMMAND_IDX[i]);
      if (!streak) continue;
      bool visible;
      int16_t percent;
      weather_heavy_rain_streak_state(step, i, &visible, &percent);
      gdraw_command_set_stroke_color(streak, visible ? ink : GColorClear);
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
  } else if (icon_index == WEATHER_ICON_INDEX_LIGHT_SNOW) {
    // Mirrors the light-rain/heavy-rain blocks above (same unconditional-
    // every-draw reasoning, same stroke-color hide trick, same rigid
    // translate), with two differences: each flake is TWO commands (a
    // "+" cross's vertical and horizontal strokes, see
    // WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX) that must move together as
    // one rigid unit, and the vertical ease is paired with a small
    // horizontal sway (see WEATHER_LIGHT_SNOW_FLAKE_SWAY_PX) so the
    // flake wanders down instead of dropping in a straight line.
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    for (int i = 0; i < WEATHER_LIGHT_SNOW_FLAKE_COUNT; i++) {
      bool visible;
      int16_t percent;
      int16_t sway_px;
      weather_light_snow_flake_state(step, i, &visible, &percent, &sway_px);
      int16_t shift_y =
          -(int16_t)(WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX * (100 - percent) / 100);
      for (int line = 0; line < 2; line++) {
        GDrawCommand *cmd = gdraw_command_list_get_command(
            list, WEATHER_LIGHT_SNOW_FLAKE_COMMAND_IDX[i][line]);
        if (!cmd) continue;
        gdraw_command_set_stroke_color(cmd, visible ? ink : GColorClear);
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
  } else if (icon_index == WEATHER_ICON_INDEX_HEAVY_SNOW) {
    // Mirrors the light-snow block above exactly (same two-command-per-
    // flake rigid unit, same vertical ease + sway), just driven by
    // weather_heavy_snow_flake_state's 3-wave delay lookup instead of
    // light-snow's 2-row boolean split.
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    for (int i = 0; i < WEATHER_HEAVY_SNOW_FLAKE_COUNT; i++) {
      bool visible;
      int16_t percent;
      int16_t sway_px;
      weather_heavy_snow_flake_state(step, i, &visible, &percent, &sway_px);
      int16_t shift_y =
          -(int16_t)(WEATHER_LIGHT_SNOW_FLAKE_FALL_OFFSET_PX * (100 - percent) / 100);
      for (int line = 0; line < 2; line++) {
        GDrawCommand *cmd = gdraw_command_list_get_command(
            list, WEATHER_HEAVY_SNOW_FLAKE_COMMAND_IDX[i][line]);
        if (!cmd) continue;
        gdraw_command_set_stroke_color(cmd, visible ? ink : GColorClear);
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
  } else if (icon_index == WEATHER_ICON_INDEX_CLOUDY) {
    // Unlike every other weather icon's animation block above, there's no
    // falling element here -- both lobes *are* the whole icon, and each
    // is a rigid outline+detail group rather than a single line, so the
    // per-lobe work is delegated to weather_cloudy_draw_lobe rather than
    // inlined the way the rain/snow blocks above are.
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    bool back_visible, front_visible;
    int16_t back_percent, front_percent;
    weather_cloudy_lobe_state(step, /*is_front=*/false, &back_visible, &back_percent);
    weather_cloudy_lobe_state(step, /*is_front=*/true, &front_visible, &front_percent);
    weather_cloudy_draw_lobe(
        gdraw_command_list_get_command(list, WEATHER_CLOUDY_BACK_OUTLINE_COMMAND_IDX),
        gdraw_command_list_get_command(list, WEATHER_CLOUDY_BACK_DETAIL_COMMAND_IDX),
        WEATHER_CLOUDY_BACK_OUTLINE, WEATHER_CLOUDY_BACK_OUTLINE_COUNT,
        WEATHER_CLOUDY_BACK_DETAIL, back_visible, back_percent, /*offset_sign=*/1, ink, background);
    weather_cloudy_draw_lobe(
        gdraw_command_list_get_command(list, WEATHER_CLOUDY_FRONT_OUTLINE_COMMAND_IDX),
        gdraw_command_list_get_command(list, WEATHER_CLOUDY_FRONT_DETAIL_COMMAND_IDX),
        WEATHER_CLOUDY_FRONT_OUTLINE, WEATHER_CLOUDY_FRONT_OUTLINE_COUNT,
        WEATHER_CLOUDY_FRONT_DETAIL, front_visible, front_percent, /*offset_sign=*/-1, ink, background);
  } else if (icon_index == WEATHER_ICON_INDEX_GENERIC) {
    // Combines sunny's ray-bounce block above and the rain/snow fall-in
    // blocks above, both driven off the single shared
    // s_weather_anim_step counter -- same "one shared step,
    // multiple tables" convention as partly-cloudy's rays+cloud block.
    // Unconditional every draw, same reasoning as every other animated
    // weather icon's block above.
    GDrawCommandList *list = gdraw_command_image_get_command_list(image);
    int16_t ray_percent = weather_generic_ray_percent(step);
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
      weather_generic_mark_state(step, i, &visible, &percent);
      gdraw_command_set_stroke_color(mark, visible ? ink : GColorClear);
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
}

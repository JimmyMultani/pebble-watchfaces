#include <pebble.h>

#define WEATHER_ICON_SIZE 24
#define WEATHER_ICON_COUNT 8
#define STEPS_ICON_SIZE 24
#define BATTERY_ICON_SIZE 24
#define HEART_ICON_SIZE 24
#define SAFE_AREA_MARGIN 6
#define NO_TEMP_READING INT32_MIN
#define NO_STEPS_READING INT32_MIN
#define NO_HEART_RATE_READING INT32_MIN
#define BADGE_EDGE_MARGIN 5
#define TIME_ROW_HEIGHT 56
#define TIME_ROW_GAP 8
#define DATE_ROW_HEIGHT 14
#define SLOT_TEXT_LEN 24

// Which complication occupies the left/bottom slots (weather is fixed on
// the right, date fixed on top — see canvas_update_proc). User-selectable
// via Clay settings.
typedef enum {
  SLOT_NONE = 0,
  SLOT_HEART = 1,
  SLOT_STEPS = 2,
  SLOT_BATTERY = 3,
} SlotType;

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
static GFont s_date_font;
static GFont s_badge_font;
static GBitmap *s_weather_icons_bitmap;
static GBitmap *s_weather_icon_bitmap;
static GBitmap *s_steps_icon_bitmap;
static GBitmap *s_battery_icon_bitmap;
static GBitmap *s_battery_icon_charging_bitmap;
static GBitmap *s_heart_icon_bitmap;

static bool s_weather_visible = true;
static SlotType s_left_slot = SLOT_HEART;
static SlotType s_bottom_slot = SLOT_BATTERY;
static bool s_use_fahrenheit = false;
// Background/text/accent are user-configurable via Clay (see custom-clay.js
// for the Dark/Light preset picker); accent only ever highlights the hour
// row (see draw_time), everything else -- date, minutes, badge icons/text,
// corner brackets -- uses the text color. Defaults here match this repo's
// shipped Dark preset and are overridden by inbox_received_callback once
// Clay sends real values, same as the other settings below.
static GColor s_color_background;
static GColor s_color_text;
static GColor s_color_accent;
static int32_t s_weather_temp = NO_TEMP_READING;
static int s_weather_icon_index = 0;
static int32_t s_steps_count = NO_STEPS_READING;
static int32_t s_heart_rate_bpm = NO_HEART_RATE_READING;
static uint8_t s_battery_percent = 100;
static bool s_battery_charging = false;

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

// The icon bitmaps (weather/steps/battery/heart) are declared with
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

static void retint_icons(GColor color) {
  retint_bitmap_to_color(s_weather_icons_bitmap, color);
  retint_bitmap_to_color(s_steps_icon_bitmap, color);
  retint_bitmap_to_color(s_battery_icon_bitmap, color);
  retint_bitmap_to_color(s_battery_icon_charging_bitmap, color);
  retint_bitmap_to_color(s_heart_icon_bitmap, color);
}

static void draw_date(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char buf[16];
  snprintf(buf, sizeof(buf), "%s %02d", MONTH_ABBR[t->tm_mon], t->tm_mday);

  // Centered in the space between the top edge and the top of the hour
  // row, not a fixed offset -- see time_row1_top_for.
  int16_t date_top = (time_row1_top_for(bounds) - DATE_ROW_HEIGHT) / 2;
  graphics_context_set_text_color(ctx, s_color_text);
  GRect frame = GRect(0, date_top, bounds.size.w, DATE_ROW_HEIGHT);
  graphics_draw_text(ctx, buf, s_date_font, frame, GTextOverflowModeFill,
                      GTextAlignmentCenter, NULL);
}

static void draw_time(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char hours[4];
  static char minutes[4];
  strftime(hours, sizeof(hours), "%H", t);
  strftime(minutes, sizeof(minutes), "%M", t);

  int16_t time_row1_top = time_row1_top_for(bounds);
  int16_t time_row2_top = time_row1_top + TIME_ROW_HEIGHT + TIME_ROW_GAP;

  // Accent color highlights the hour row only; minutes use the base text
  // color, same as everything else on the face.
  graphics_context_set_text_color(ctx, s_color_accent);
  graphics_draw_text(ctx, hours, s_time_font,
                      GRect(0, time_row1_top, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_context_set_text_color(ctx, s_color_text);
  graphics_draw_text(ctx, minutes, s_time_font,
                      GRect(0, time_row2_top, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Narrow badge: icon above a text value, centered in the gap between the
// time block's measured edge and the safe circle's edge on the given side,
// at the screen's true vertical center — where the inscribed circle is at
// its widest. Shared by the weather (right) and left-slot badges.
// content_width is measured once across *both* badges by the caller (see
// canvas_update_proc) and passed in here, rather than each badge sizing
// itself from its own text -- otherwise a wider value on one side (e.g.
// weather's "-15°C" vs. a "100" bpm reading) makes that badge visibly
// bigger than its counterpart instead of the two matching.
static void draw_narrow_badge(GContext *ctx, GRect bounds, SafeArea area,
                               bool on_right, GBitmap *icon, int16_t icon_size,
                               const char *text, int16_t content_width) {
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
  int16_t column_center_x = on_right ? area.center_x + column_offset
                                      : area.center_x - column_offset;

  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);

  int16_t content_height = icon_size + 2 + text_size.h;
  int16_t content_top = area.center_y - content_height / 2;

  // On narrower platforms (e.g. emery) the midpoint between the time block's
  // edge and the safe edge can sit too close to the true screen edge for a
  // wide value (e.g. "100%+") to fit — clamp the shared center so the whole
  // icon+text+bracket group stays fully on-screen instead of clipping.
  // BADGE_EDGE_MARGIN keeps the box's outer edge from landing exactly on
  // bounds.size.w/0: confirmed via a worst-case "-15°C" stress test that
  // graphics_draw_text silently drops the leading character of a centered
  // string when its box's far edge lands exactly on the layer's boundary
  // (off-by-one in Pebble's own text clipping, not a bug in this math) --
  // any nonzero margin avoids it, this repo just needs one consistently.
  int16_t half_padded_width = content_width / 2 + 10;
  if (column_center_x - half_padded_width < BADGE_EDGE_MARGIN) {
    column_center_x = half_padded_width + BADGE_EDGE_MARGIN;
  } else if (column_center_x + half_padded_width > bounds.size.w - BADGE_EDGE_MARGIN) {
    column_center_x = bounds.size.w - BADGE_EDGE_MARGIN - half_padded_width;
  }
  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(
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
      GRect(column_center_x - text_size.w / 2 - 20, content_top + icon_size + 2, text_size.w + 40, text_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void format_weather_text(char *buf, size_t len) {
  // No degree sign -- graphics_draw_text silently drops the *leading*
  // character of any string containing it in a narrow badge box (isolated
  // via extensive A/B testing: box width/position/alignment/glyph-bounds
  // fixes all failed to help specifically this glyph, while identical
  // ASCII-only strings of the same length rendered fine -- see CLAUDE.md).
  // Same treatment as battery's dropped "%": bare unit letter instead of
  // chasing the underlying rendering bug further.
  if (s_weather_temp == NO_TEMP_READING) {
    snprintf(buf, len, "..");
  } else if (s_use_fahrenheit) {
    snprintf(buf, len, "%dF", (int)s_weather_temp);
  } else {
    // Celsius is the implicit default (bare number, no suffix at all);
    // Fahrenheit is the one case worth calling out explicitly.
    snprintf(buf, len, "%d", (int)s_weather_temp);
  }
}

// The wider of a badge's icon and its rendered text -- the raw ingredient
// for the shared content_width both narrow badges are drawn at (see
// canvas_update_proc and draw_narrow_badge).
static int16_t measure_badge_content_width(GRect bounds, int16_t icon_size, const char *text) {
  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);
  return icon_size > text_size.w ? icon_size : text_size.w;
}

// Right-side badge: weather icon above temperature.
static void draw_weather_badge(GContext *ctx, GRect bounds, SafeArea area, int16_t content_width) {
  if (!s_weather_visible) return;

  static char temp_buf[16];
  format_weather_text(temp_buf, sizeof(temp_buf));

  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  s_weather_icon_bitmap = gbitmap_create_as_sub_bitmap(
      s_weather_icons_bitmap,
      GRect(s_weather_icon_index * WEATHER_ICON_SIZE, 0, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));

  draw_narrow_badge(ctx, bounds, area, /*on_right=*/true, s_weather_icon_bitmap,
                     WEATHER_ICON_SIZE, temp_buf, content_width);
}

// Resolves a SlotType to its current icon/size/value text. SLOT_NONE yields
// a NULL icon; callers must check for that before drawing.
static void get_slot_content(SlotType type, GBitmap **icon_out, int16_t *icon_size_out,
                              char *text_out, size_t text_len) {
  switch (type) {
    case SLOT_HEART:
      *icon_out = s_heart_icon_bitmap;
      *icon_size_out = HEART_ICON_SIZE;
      if (s_heart_rate_bpm == NO_HEART_RATE_READING) {
        snprintf(text_out, text_len, "--");
      } else {
        snprintf(text_out, text_len, "%d", (int)s_heart_rate_bpm);
      }
      break;
    case SLOT_STEPS:
      *icon_out = s_steps_icon_bitmap;
      *icon_size_out = STEPS_ICON_SIZE;
      if (s_steps_count == NO_STEPS_READING) {
        snprintf(text_out, text_len, "--");
      } else {
        snprintf(text_out, text_len, "%d", (int)s_steps_count);
      }
      break;
    case SLOT_BATTERY:
      *icon_out = s_battery_charging ? s_battery_icon_charging_bitmap : s_battery_icon_bitmap;
      *icon_size_out = BATTERY_ICON_SIZE;
      // Bare number, no "%" -- the stock font's "%" glyph has two tiny
      // isolated dot marks that alias into a checkerboard at any point
      // size we use (not just 24px, as first assumed); the battery icon
      // already makes the value's meaning clear without the symbol.
      snprintf(text_out, text_len, "%d", s_battery_percent);
      break;
    case SLOT_NONE:
    default:
      *icon_out = NULL;
      *icon_size_out = 0;
      text_out[0] = '\0';
      break;
  }
}

// Left slot: whichever complication the user assigned, drawn as a narrow
// corner-bracket badge (mirrors the fixed weather badge on the right).
static void draw_left_slot(GContext *ctx, GRect bounds, SafeArea area, int16_t content_width) {
  if (s_left_slot == SLOT_NONE) return;

  GBitmap *icon;
  int16_t icon_size;
  static char text[SLOT_TEXT_LEN];
  get_slot_content(s_left_slot, &icon, &icon_size, text, sizeof(text));

  draw_narrow_badge(ctx, bounds, area, /*on_right=*/false, icon, icon_size, text, content_width);
}

// Bottom slot: whichever complication the user assigned, drawn as a wide
// icon+value row (icon left, value right, centered as one unit). Uses
// s_badge_font, PixelRound.ttf at pixelHeight 14 — this font's 7-row grid
// fills its entire 490-unit em (unitsPerEm == 7 * cell size), so
// pixelHeight equals actual rendered height exactly, unlike the old
// VisitorTT1-based font. 14 == 2*7, landing each grid cell on an exact
// 2-physical-pixel square, and is also one of this font's clean sizes
// with no FreeType mono-hinting advance-width bug (see CLAUDE.md) — no
// trackingAdjust needed.
static void draw_wide_row(GContext *ctx, GRect bounds, SafeArea area,
                           GBitmap *icon, int16_t icon_size, const char *text) {
  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentLeft);

  int16_t gap = 6;
  int16_t total_width = icon_size + gap + text_size.w;

  // Centered in the space between the bottom of the minute row and the
  // bottom edge, not a fixed margin -- mirrors draw_date's treatment of
  // the space above the hour row.
  int16_t minutes_bottom = time_row1_top_for(bounds) + TIME_ROW_HEIGHT + TIME_ROW_GAP + TIME_ROW_HEIGHT;
  int16_t available_below = bounds.size.h - minutes_bottom;
  int16_t row_top = minutes_bottom + (available_below - icon_size) / 2;
  int16_t start_x = area.center_x - total_width / 2;

  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(ctx, icon, GRect(start_x, row_top, icon_size, icon_size));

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
      GRect(start_x + icon_size + gap, text_top, text_size.w + 40, text_size.h),
      GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void draw_bottom_slot(GContext *ctx, GRect bounds, SafeArea area) {
  if (s_bottom_slot == SLOT_NONE) return;

  GBitmap *icon;
  int16_t icon_size;
  static char text[SLOT_TEXT_LEN];
  get_slot_content(s_bottom_slot, &icon, &icon_size, text, sizeof(text));

  draw_wide_row(ctx, bounds, area, icon, icon_size, text);
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  SafeArea area = safe_area_for(bounds);

  graphics_context_set_fill_color(ctx, s_color_background);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  draw_date(ctx, bounds);
  draw_time(ctx, bounds);

  // The two narrow badges share one bracket width (see draw_narrow_badge)
  // rather than each sizing its own from its own text, so measure both
  // sides' content up front.
  int16_t badge_content_width = 0;
  if (s_weather_visible) {
    static char weather_text[16];
    format_weather_text(weather_text, sizeof(weather_text));
    int16_t w = measure_badge_content_width(bounds, WEATHER_ICON_SIZE, weather_text);
    if (w > badge_content_width) badge_content_width = w;
  }
  if (s_left_slot != SLOT_NONE) {
    GBitmap *icon;
    int16_t icon_size;
    static char left_text[SLOT_TEXT_LEN];
    get_slot_content(s_left_slot, &icon, &icon_size, left_text, sizeof(left_text));
    int16_t w = measure_badge_content_width(bounds, icon_size, left_text);
    if (w > badge_content_width) badge_content_width = w;
  }

  draw_weather_badge(ctx, bounds, area, badge_content_width);
  draw_left_slot(ctx, bounds, area, badge_content_width);
  draw_bottom_slot(ctx, bounds, area);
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

static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
  Tuple *weather_visible_tuple = dict_find(iterator, MESSAGE_KEY_showWeather);
  if (weather_visible_tuple) {
    s_weather_visible = weather_visible_tuple->value->int32 != 0;
  }

  // Clay's `select` fields always send string values (e.g. "1"), never
  // coerced to numbers unlike slider/numeric input — see @rebble/clay's
  // README. Parse via atoi rather than reading ->value->int32.
  Tuple *left_slot_tuple = dict_find(iterator, MESSAGE_KEY_leftSlotType);
  if (left_slot_tuple) {
    s_left_slot = (SlotType)atoi(left_slot_tuple->value->cstring);
  }

  Tuple *bottom_slot_tuple = dict_find(iterator, MESSAGE_KEY_bottomSlotType);
  if (bottom_slot_tuple) {
    s_bottom_slot = (SlotType)atoi(bottom_slot_tuple->value->cstring);
  }

  Tuple *use_fahrenheit_tuple = dict_find(iterator, MESSAGE_KEY_weatherUseFahrenheit);
  if (use_fahrenheit_tuple) {
    s_use_fahrenheit = use_fahrenheit_tuple->value->int32 != 0;
  }

  Tuple *temp_tuple = dict_find(iterator, MESSAGE_KEY_weatherTemp);
  if (temp_tuple) {
    s_weather_temp = temp_tuple->value->int32;
  }

  Tuple *icon_tuple = dict_find(iterator, MESSAGE_KEY_weatherIconIndex);
  if (icon_tuple) {
    int index = icon_tuple->value->int32;
    if (index >= 0 && index < WEATHER_ICON_COUNT) {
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
    window_set_background_color(s_main_window, s_color_background);
  }

  Tuple *text_tuple = dict_find(iterator, MESSAGE_KEY_colorText);
  if (text_tuple) {
    s_color_text = GColorFromHEX(text_tuple->value->int32);
    retint_icons(s_color_text);
  }

  Tuple *accent_tuple = dict_find(iterator, MESSAGE_KEY_colorAccent);
  if (accent_tuple) {
    s_color_accent = GColorFromHEX(accent_tuple->value->int32);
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

static void update_heart_rate_data() {
  time_t now = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricHeartRateBPM, now, now);
  if (mask & HealthServiceAccessibilityMaskAvailable) {
    s_heart_rate_bpm = health_service_peek_current_value(HealthMetricHeartRateBPM);
  } else {
    s_heart_rate_bpm = NO_HEART_RATE_READING;
  }
}

static void health_handler(HealthEventType event, void *context) {
  update_steps_data();
  update_heart_rate_data();
  layer_mark_dirty(s_canvas_layer);
}

// ============================================================================
// Time handling
// ============================================================================

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_steps_data();
  update_heart_rate_data();
  update_battery_data();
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

  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_56));
  s_date_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_14));
  s_badge_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_PIXEL_ROUND_14));

  s_weather_icons_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_WEATHER_ICONS);
  s_steps_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_STEPS_ICON);
  s_battery_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_BATTERY_ICON);
  s_battery_icon_charging_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_BATTERY_ICON_CHARGING);
  s_heart_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_HEART_ICON);
  retint_icons(s_color_text);

  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
}

static void main_window_unload(Window *window) {
  layer_destroy(s_canvas_layer);
  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  gbitmap_destroy(s_weather_icons_bitmap);
  gbitmap_destroy(s_steps_icon_bitmap);
  gbitmap_destroy(s_battery_icon_bitmap);
  gbitmap_destroy(s_battery_icon_charging_bitmap);
  gbitmap_destroy(s_heart_icon_bitmap);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_date_font);
  fonts_unload_custom_font(s_badge_font);
}

static void init() {
  // Dark preset defaults (see custom-clay.js); overridden once Clay sends
  // real values via inbox_received_callback, same as the other settings.
  s_color_background = GColorBlack;
  s_color_text = GColorFromRGB(170, 170, 255);
  s_color_accent = GColorFromRGB(0, 255, 255);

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

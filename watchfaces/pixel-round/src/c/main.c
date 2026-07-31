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
#define BADGE_PADDING 5
#define BRACKET_LEG 6
#define TIME_ROW_HEIGHT 120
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

// Calibrated per-platform Y offsets for the 120px-tall time row frames (see
// CLAUDE.md's "Classic SDK gotchas" — Visitor TT1 at 112px renders its
// glyph well below a box's top edge, an empirically-measured font-metrics
// quirk, not a bug). Re-measure via a screenshot pixel-scan if the font,
// row height, or row count changes.
#if defined(PBL_ROUND)
#define TIME_ROW1_TOP 11
#define TIME_ROW2_TOP 82
#define DATE_ROW_TOP 17
#else
#define TIME_ROW1_TOP -7
#define TIME_ROW2_TOP 67
#define DATE_ROW_TOP 1
#endif

static Window *s_main_window;
static Layer *s_canvas_layer;
static GFont s_time_font;
static GFont s_date_font;
static GFont s_small_font;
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

static void draw_corner_brackets(GContext *ctx, GRect box) {
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 1);

  int16_t x0 = box.origin.x, y0 = box.origin.y;
  int16_t x1 = box.origin.x + box.size.w, y1 = box.origin.y + box.size.h;

  // Top-left
  graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x0 + BRACKET_LEG, y0));
  graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x0, y0 + BRACKET_LEG));
  // Top-right
  graphics_draw_line(ctx, GPoint(x1, y0), GPoint(x1 - BRACKET_LEG, y0));
  graphics_draw_line(ctx, GPoint(x1, y0), GPoint(x1, y0 + BRACKET_LEG));
  // Bottom-left
  graphics_draw_line(ctx, GPoint(x0, y1), GPoint(x0 + BRACKET_LEG, y1));
  graphics_draw_line(ctx, GPoint(x0, y1), GPoint(x0, y1 - BRACKET_LEG));
  // Bottom-right
  graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x1 - BRACKET_LEG, y1));
  graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x1, y1 - BRACKET_LEG));
}

static void draw_date(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char buf[16];
  snprintf(buf, sizeof(buf), "%s %02d", MONTH_ABBR[t->tm_mon], t->tm_mday);

  graphics_context_set_text_color(ctx, GColorWhite);
  GRect frame = GRect(0, DATE_ROW_TOP, bounds.size.w, 34);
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

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, hours, s_time_font,
                      GRect(0, TIME_ROW1_TOP, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, minutes, s_time_font,
                      GRect(0, TIME_ROW2_TOP, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Narrow corner-bracket badge: icon above a text value, centered in the gap
// between the time block's measured edge and the safe circle's edge on the
// given side, at the screen's true vertical center — where the inscribed
// circle is at its widest. Shared by the weather (right) and battery (left)
// badges.
static void draw_narrow_badge(GContext *ctx, GRect bounds, SafeArea area,
                               bool on_right, GBitmap *icon, int16_t icon_size,
                               const char *text) {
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

  int16_t content_width = icon_size > text_size.w ? icon_size : text_size.w;
  int16_t content_height = icon_size + 2 + text_size.h;
  int16_t content_top = area.center_y - content_height / 2;

  // On narrower platforms (e.g. emery) the midpoint between the time block's
  // edge and the safe edge can sit too close to the true screen edge for a
  // wide value (e.g. "100%+") to fit — clamp the shared center so the whole
  // icon+text+bracket group stays fully on-screen instead of clipping.
  int16_t half_padded_width = content_width / 2 + 10;
  if (column_center_x - half_padded_width < 0) {
    column_center_x = half_padded_width;
  } else if (column_center_x + half_padded_width > bounds.size.w) {
    column_center_x = bounds.size.w - half_padded_width;
  }

  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(
      ctx, icon,
      GRect(column_center_x - icon_size / 2, content_top, icon_size, icon_size));

  // Build each box as center +/- a single half-width rather than
  // "center - w/2 - pad" for the left edge and "w + 2*pad" for the total
  // width -- those two expressions only agree when content_width is even;
  // for odd content_width the left edge truncates while the width doesn't,
  // making the box (and the badge on the wider-content side, e.g. weather)
  // land up to 1px off-center relative to the narrower-content badge.
  int16_t badge_half_width = content_width / 2 + BADGE_PADDING;

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(
      ctx, text, s_badge_font,
      GRect(column_center_x - half_padded_width, content_top + icon_size + 2, 2 * half_padded_width, text_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  GRect badge_box = GRect(
      column_center_x - badge_half_width,
      content_top - BADGE_PADDING,
      2 * badge_half_width,
      content_height + 2 * BADGE_PADDING);
  draw_corner_brackets(ctx, badge_box);
}

// Right-side badge: weather icon above temperature.
static void draw_weather_badge(GContext *ctx, GRect bounds, SafeArea area) {
  if (!s_weather_visible) return;

  static char temp_buf[16];
  if (s_weather_temp == NO_TEMP_READING) {
    snprintf(temp_buf, sizeof(temp_buf), "..");
  } else {
    snprintf(temp_buf, sizeof(temp_buf), "%d%s%s", (int)s_weather_temp, "\xc2\xb0",
             s_use_fahrenheit ? "F" : "C");
  }

  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  s_weather_icon_bitmap = gbitmap_create_as_sub_bitmap(
      s_weather_icons_bitmap,
      GRect(s_weather_icon_index * WEATHER_ICON_SIZE, 0, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));

  draw_narrow_badge(ctx, bounds, area, /*on_right=*/true, s_weather_icon_bitmap,
                     WEATHER_ICON_SIZE, temp_buf);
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
static void draw_left_slot(GContext *ctx, GRect bounds, SafeArea area) {
  if (s_left_slot == SLOT_NONE) return;

  GBitmap *icon;
  int16_t icon_size;
  static char text[SLOT_TEXT_LEN];
  get_slot_content(s_left_slot, &icon, &icon_size, text, sizeof(text));

  draw_narrow_badge(ctx, bounds, area, /*on_right=*/false, icon, icon_size, text);
}

// Bottom slot: whichever complication the user assigned, drawn as a wide
// icon+value row (icon left, value right, centered as one unit). Uses
// s_badge_font (18px), not s_small_font (24px) — the "%" glyph's two tiny
// dot features alias into a visible checkerboard at 24px on-device (seen
// while verifying the battery badge moved here from the narrow left slot,
// back when this row still showed a "%" suffix). 18px was picked instead
// of bumping to 24px for this reason, on top of it being one of the sizes
// unaffected by the FreeType mono-hinting advance-width bug (see CLAUDE.md).
static void draw_wide_row(GContext *ctx, GRect bounds, SafeArea area,
                           GBitmap *icon, int16_t icon_size, const char *text) {
  GSize text_size = graphics_text_layout_get_content_size(
      text, s_badge_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentLeft);

  int16_t gap = 6;
  int16_t total_width = icon_size + gap + text_size.w;
  int16_t row_bottom_margin = 14;
  int16_t row_top = bounds.size.h - row_bottom_margin - icon_size;
  int16_t start_x = area.center_x - total_width / 2;

  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(ctx, icon, GRect(start_x, row_top, icon_size, icon_size));

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(
      ctx, text, s_badge_font,
      GRect(start_x + icon_size + gap, row_top - 2, text_size.w + 10, icon_size + 4),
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

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  draw_date(ctx, bounds);
  draw_time(ctx, bounds);
  draw_weather_badge(ctx, bounds, area);
  draw_left_slot(ctx, bounds, area);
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

  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_112));
  s_date_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_32));
  s_small_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_24));
  s_badge_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_18));

  s_weather_icons_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_WEATHER_ICONS);
  s_steps_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_STEPS_ICON);
  s_battery_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_BATTERY_ICON);
  s_battery_icon_charging_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_BATTERY_ICON_CHARGING);
  s_heart_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_HEART_ICON);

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
  fonts_unload_custom_font(s_small_font);
  fonts_unload_custom_font(s_badge_font);
}

static void init() {
  s_main_window = window_create();
  window_set_background_color(s_main_window, GColorBlack);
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
